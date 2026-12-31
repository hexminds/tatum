/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 反汇编器单元测试（ADR-0053 / docs/design-disassembler.md）。
 *
 * 一张表同时验两件事：
 *   1. 解码文本 —— bytes → text 与期望逐字符一致；
 *   2. 往返 —— text 重新汇编出的字节与原字节逐字节一致。
 * 往返是反汇编器的**根本判据**：只有能被 tatum 重新汇编出同样字节的
 * 文本才算合格。少数编码（64 位 RIP 相对）在源语言里没有对应写法，
 * 打 no_rt 标记只验解码。
 *
 * 表按「编码种类」而非助记符组织：每种 kind、每种 ModRM 寻址、每种
 * 前缀都要有一条，缺一类就等于那一类没有回归保护。 */

#include "test.h"

#include "diag.h"
#include "lang_disasm.h"
#include "lang_run.h"
#include "opts.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define HEX_MAX  32
#define SRC_MAX  4096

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

/* 用 lang 前端把一段源码装配成 flat binary。 */
static bool assemble(const char *src, unsigned char *out, size_t cap,
                     size_t *out_n) {
    LangRunImage img;
    Diag         diag;

    lang_run_image_init(&img);
    diag_init(&diag, quiet_sink, NULL);
    diag_set_max_errors(&diag, TATUM_DEFAULT_MAX_ERRORS);
    Diag *prev = diag_bind(&diag);
    bool  ok = lang_run_image("<disasm-test>", src, &img);
    diag_unbind(prev);

    *out_n = 0;
    if (ok && img.bytes.len <= cap) {
        memcpy(out, img.bytes.data, img.bytes.len);
        *out_n = img.bytes.len;
    } else {
        ok = false;
    }
    lang_run_image_free(&img);
    return ok;
}

/* "66 0F 58 C1" → 字节数组。返回字节数，-1 表示格式错。 */
static int parse_hex(const char *hex, unsigned char *out, size_t cap) {
    size_t n = 0;
    const char *p = hex;

    while (*p) {
        while (*p == ' ') {
            p++;
        }
        if (!*p) {
            break;
        }
        if (!((p[0] >= '0' && p[0] <= '9') || (p[0] >= 'A' && p[0] <= 'F') ||
              (p[0] >= 'a' && p[0] <= 'f')) ||
            !((p[1] >= '0' && p[1] <= '9') || (p[1] >= 'A' && p[1] <= 'F') ||
              (p[1] >= 'a' && p[1] <= 'f'))) {
            return -1;
        }
        if (n >= cap) {
            return -1;
        }
        unsigned v = 0;
        for (int k = 0; k < 2; k++) {
            char c = p[k];
            v = v * 16 + (unsigned)((c >= '0' && c <= '9')
                                        ? c - '0'
                                        : ((c | 0x20) - 'a' + 10));
        }
        out[n++] = (unsigned char)v;
        p += 2;
    }
    return (int)n;
}

typedef struct {
    int         bits;
    const char *hex;
    const char *text;
    bool        no_rt; /* 源语言无法表达这条编码：只验解码 */
} DecCase;

/* 覆盖清单（kind 编号见 lang_insn_tables.h）：
 *   kind 4 GPR（/r、/n、/s、/N、/o、/f） · kind 2 FIXED · kind 5 分支
 *   kind 8 MOFFS · kind 7 远指针 · kind 9 ENTER · kind 3 x87
 *   kind 10 3DNow! · kind 1 传统 SSE（pp = 0/1/2/3） · 字符串族 · in/out
 *   描述符族（0F 00 / 0F 01） · 全部前缀（段/66/67/lock/F2/F3） · db 退化
 *   kind 0 VEX（C5/C4、pp 四档、L0/L1、role 0/NDS/NDD/NDS3、/s、GPR） */
static const DecCase DEC_CASES[] = {
    /* --- FIXED 与 /o --- */
    {16, "90", "nop", false},
    {64, "90", "nop", false},
    {16, "93", "xchg bx, ax", false},
    {16, "66 93", "xchg ebx, eax", false},
    {64, "48 93", "xchg rbx, rax", false},
    {16, "C3", "ret", false},
    {16, "CB", "retf", false},
    {16, "CC", "int3", false},
    {16, "9C", "pushf", false},
    {16, "FA", "cli", false},
    {16, "F4", "hlt", false},
    {64, "0F 05", "syscall", false},
    /* TC-398 + ADR-0249: bare `sysret` (`0F 07`) and REX.W `o64 sysret`
     * (`48 0F 07`) must decode and round-trip separately; `sysretq` is retired;
     * `xrstor64` (`0F AE /5`) had no disassembler case. */
    {64, "0F 07", "sysret", false},
    {64, "48 0F 07", "o64 sysret", false},
    {64, "48 0F AE 28", "xrstor64 [rax]", false},
    {16, "F1", "icebp", false},

    /* --- GPR /r，8/16/32/64 四条宽度 --- */
    {16, "88 D8", "mov al, bl", false},
    {16, "89 D8", "mov ax, bx", false},
    {16, "66 89 D8", "mov eax, ebx", false},
    {64, "48 89 D8", "mov rax, rbx", false},

    /* --- 16 位寻址的八种组合 --- */
    {16, "8A 07", "mov al, byte [bx]", false},
    {16, "8B 07", "mov ax, word [bx]", false},
    {16, "03 00", "add ax, word [bx+si]", false},
    {16, "03 01", "add ax, word [bx+di]", false},
    {16, "03 04", "add ax, word [si]", false},
    {16, "03 06 34 12", "add ax, word [0x1234]", false},
    {16, "03 47 04", "add ax, word [bx+0x4]", false},
    {16, "03 87 34 12", "add ax, word [bx+0x1234]", false},

    /* --- 32/64 位 SIB 与 RIP 相对 --- */
    {64, "03 04 25 34 12 00 00", "add eax, dword [0x1234]", false},
    {64, "03 04 8D 34 12 00 00", "add eax, dword [rcx*4+0x1234]", false},
    {64, "03 05 34 12 00 00", "add eax, dword [0x1234]", true},

    /* --- /n、/N、/s 与立即数 --- */
    {16, "C6 07 12", "mov byte [bx], 0x12", false},
    {16, "C7 07 34 12", "mov word [bx], 0x1234", false},
    {16, "83 C0 12", "add ax, 0x12", false},
    {16, "81 C3 34 12", "add bx, 0x1234", false},
    {16, "05 34 12", "add ax, 0x1234", false},

    /* --- 分支：rel8 / rel16 / 条件 / jcxz 族 --- */
    {16, "EB FE", "jmp 0x0", false},
    {16, "E9 00 01", "jmp 0x103", false},
    {16, "74 05", "je 0x7", false},
    {16, "E3 00", "jcxz 0x2", false},
    {16, "E2 FE", "loop 0x0", false},

    /* --- MOFFS / 远指针 / ENTER --- */
    {16, "A0 34 12", "mov al, [0x1234]", false},
    {16, "A3 34 12", "mov [0x1234], ax", false},
    {16, "EA 78 56 34 12", "jmp 0x1234:0x5678", false},
    {16, "C8 10 00 00", "enter 0x10, 0x0", false},

    /* --- x87 --- */
    {16, "D8 C1", "fadd st0, st1", false},
    {16, "D8 07", "fadd dword [bx]", false},
    {16, "DB 2F", "fld tword [bx]", false},
    {16, "9B", "fwait", false},
    {16, "DF E0", "fnstsw", false},
    /* TC-208 / ADR-0151：x87 零操作数隐含形式。新增 FIXED 行在桶内以
     * rank 0 胜出，同字节的既有 `p` 行按行序被前者压住，因此全部 22
     * 个字节模式都渲染成零操作数写法。 */
    {16, "D9 C1", "fld", false},
    {16, "DD D1", "fst", false},
    {16, "DD D9", "fstp", false},
    {16, "DD C1", "ffree", false},
    {16, "DB F1", "fcomi", false},
    {16, "DF F1", "fcomip", false},
    {16, "DB E9", "fucomi", false},
    {16, "DF E9", "fucomip", false},
    {16, "DA C1", "fcmovb", false},
    {16, "DA C9", "fcmove", false},
    {16, "DA D1", "fcmovbe", false},
    {16, "DA D9", "fcmovu", false},
    {16, "DB C1", "fcmovnb", false},
    {16, "DB C9", "fcmovne", false},
    {16, "DB D1", "fcmovnbe", false},
    {16, "DB D9", "fcmovnu", false},
    {16, "DE C1", "fadd", false},
    {16, "DE C9", "fmul", false},
    {16, "DE E9", "fsub", false},
    {16, "DE E1", "fsubr", false},
    {16, "DE F9", "fdiv", false},
    {16, "DE F1", "fdivr", false},

    /* --- 3DNow! 与 MMX --- */
    {64, "0F 0F C1 9E", "pfadd mm0, mm1", false},
    {64, "0F 6F CA", "movq mm1, mm2", false},

    /* --- 传统 SSE：pp = 0/1/2/3 --- */
    {64, "0F 57 C1", "xorps xmm0, xmm1", false},
    {64, "66 0F FC C1", "paddb xmm0, xmm1", false},
    {64, "F2 0F 58 C1", "addsd xmm0, xmm1", false},
    {64, "F3 0F 58 C1", "addss xmm0, xmm1", false},

    /* --- 字符串族（手写表镜像） --- */
    {16, "A4", "movsb", false},
    {16, "A5", "movsw", false},
    {64, "66 A5", "movsw", false},
    {64, "48 A5", "movsq", false},
    {64, "F3 A4", "rep movsb", false},

    /* --- 描述符族（手写分派镜像） --- */
    {16, "0F 00 C0", "sldt ax", false},
    {16, "66 0F 00 C0", "sldt eax", false},
    {16, "0F 01 E0", "smsw ax", false},
    {16, "0F 01 06 34 12", "sgdt [0x1234]", false},

    /* --- in/out（手写分派镜像） --- */
    {16, "EC", "in al, dx", false},
    {16, "ED", "in ax, dx", false},
    {16, "E4 12", "in al, 0x12", false},
    {16, "EE", "out dx, al", false},

    /* --- 前缀：lock / 段 / 67 --- */
    {16, "F0 01 07", "lock add word [bx], ax", false},
    {16, "26 8B 07", "mov ax, word es:[bx]", false},
    {16, "2E A1 34 12", "mov ax, cs:[0x1234]", false},
    {16, "67 8B 07", "mov ax, word [edi]", false},

    /* --- VEX 两字节前缀（C5）：pp 四档 × L 两档 --- */
    {64, "C5 E8 58 CB", "vaddps xmm1, xmm2, xmm3", false},
    {64, "C5 EC 58 CB", "vaddps ymm1, ymm2, ymm3", false},
    {64, "C5 E9 58 CB", "vaddpd xmm1, xmm2, xmm3", false},
    {64, "C5 EA 58 CB", "vaddss xmm1, xmm2, xmm3", false},
    {64, "C5 EB 58 CB", "vaddsd xmm1, xmm2, xmm3", false},

    /* --- VEX 三字节前缀（C4）：map 2/3、W=1、R/X/B 扩展位取反 --- */
    {64, "C4 E2 69 00 CB", "vpshufb xmm1, xmm2, xmm3", false},
    {64, "C4 E3 6D 06 CB 01", "vperm2f128 ymm1, ymm2, ymm3, 0x1", false},
    {64, "C4 E3 FD 00 CA 03", "vpermq ymm1, ymm2, 0x3", false},
    {64, "C5 68 58 C3", "vaddps xmm8, xmm2, xmm3", false},
    {64, "C4 C1 28 58 CB", "vaddps xmm1, xmm10, xmm11", false},

    /* --- 操作数位置：NDS（vvvv=ops[1]）、NDD（vvvv=ops[0]）、
     *     NDS3（vvvv=ops[2]）、无 vvvv（vvvv=1111 退化） --- */
    {64, "C5 E8 C2 CB 00", "vcmpps xmm1, xmm2, xmm3, 0x0", false},
    {64, "C5 F1 71 F2 03", "vpsllw xmm1, xmm2, 0x3", false},  /* NDD + /6 组 */
    {64, "C4 E2 68 F7 C1", "bextr eax, ecx, edx", false},    /* NDS3 */
    {64, "C5 FD 6F C1", "vmovdqa ymm0, ymm1", false},        /* vvvv=1111 */
    {64, "C5 F9 10 C1", "vmovupd xmm0, xmm1", false},
    {64, "C5 FB 10 C1", "vmovsd xmm0, xmm0, xmm1", false},   /* vvvv 当真源 */

    /* --- /s（store）与 VEX 内存寻址 --- */
    {64, "C5 FA 11 08", "vmovss dword [rax], xmm1", false},
    {64, "C5 E8 58 08", "vaddps xmm1, xmm2, [rax]", false},
    {64, "C5 E8 58 48 10", "vaddps xmm1, xmm2, [rax+0x10]", false},
    {64, "C5 E8 58 8C 8B 34 12 00 00",
     "vaddps xmm1, xmm2, [rbx+rcx*4+0x1234]", false},
    {64, "C5 FE 6F 48 20", "vmovdqu ymm1, [rax+0x20]", false},

    /* --- VEX 的 GPR 形式（BMI）与无操作数形式 --- */
    {64, "C4 E2 70 F2 C2", "andn eax, ecx, edx", false},
    {64, "C5 F8 77", "vzeroupper", false},
    {64, "C5 FC 77", "vzeroall", false},          /* 只差 W 位 */

    /* --- AMD FMA4：/is4 尾随字节与三操作数糖衣（ADR-0197 / TC-280） --- */
    {64, "C4 E3 71 68 C2 30", "vfmaddps xmm0, xmm1, xmm2, xmm3", false},
    {64, "67 C4 E3 71 68 00 30", "vfmaddps xmm0, xmm1, [eax], xmm3", false},
    {64, "67 C4 E3 F1 68 00 20", "vfmaddps xmm0, xmm1, xmm2, [eax]", false},
    {64, "C4 E3 79 68 C1 20", "vfmaddps xmm0, xmm0, xmm1, xmm2", false},
    {64, "C4 E3 71 6A C2 30", "vfmaddss xmm0, xmm1, xmm2, xmm3", false},
    {64, "C4 E3 75 5C C2 30", "vfmaddsubps ymm0, ymm1, ymm2, ymm3", false},

    /* --- W 位与形式不符：不许硬认（vpermq 只有 W1、vpshufb 只有 W0） --- */
    {64, "C4 E3 7D 00", "db 0xC4, 0xE3, 0x7D, 0x00", false},
    {64, "C4 E2 E9 00", "db 0xC4, 0xE2, 0xE9, 0x00", false},

    /* --- 16/32 位下 C5/C4 是 LDS/LES，不是 VEX（Intel SDM） --- */
    {16, "C5 00", "lds ax, word [bx+si]", false},
    {16, "C4 00", "les ax, word [bx+si]", false},
    {32, "C5 00", "lds eax, dword [eax]", false},

    /* --- 累加器短形式（05/25/2D/3D/A9）：`al`/`ax`/`eax`/`rax` 四行同编码，
     * 尺寸承载者不参与 form_width 时 `ax,imm`（iw 恒 2 字节）会抢先匹配 --- */
    {16, "05 2C 01", "add ax, 0x12c", false},
    {64, "05 2C 01 00 00", "add eax, 0x12c", false},
    {64, "48 05 2C 01 00 00", "add rax, 0x12c", false},
    {64, "25 FF 00 00 00", "and eax, 0xff", false},
    {64, "48 3D 7F FF FF FF", "cmp rax, -0x81", false},
    {64, "2D 00 00 00 80", "sub eax, -0x80000000", false},
    {64, "A9 01 00 00 00", "test eax, 0x1", false},
    {64, "48 A9 01 00 00 00", "test rax, 0x1", false},

    /* --- 长立即数形式的 strict 标注（TC-070 / ADR-0054 D8） ---
     * 汇编器择优会把这些长形式重编成 imm8 形式（83 / 6A / 6B），反汇编
     * 因此必须标 strict 才能往返。最后三条是反例：值超出 int8（0x12c）、
     * 或没有能接住该寄存器的 imm8 形式（mov eax 的 C6 只收 gprm8），
     * 都不该标。 */
    {64, "48 05 05 00 00 00", "add rax, strict dword 0x5", false},
    {64, "48 3D 0B 00 00 00", "cmp rax, strict dword 0xb", false},
    {64, "68 21 00 00 00", "push strict dword 0x21", false},
    {64, "48 69 C0 05 00 00 00", "imul rax, rax, strict dword 0x5", false},
    {64, "48 69 C3 07 00 00 00", "imul rax, rbx, strict dword 0x7", false},
    {64, "B8 05 00 00 00", "mov eax, 0x5", false},
    {64, "48 83 C0 06", "add rax, 0x6", false},
    {64, "6A 06", "push 0x6", false},

    /* --- TC-303 / ADR-0215：`push imm` 的操作数尺寸（0x66）。
     *     裸宽度前缀=操作数尺寸；值放得进 int8 时 6A 会更短，68 必须
     *     用 strict 钉住字段宽度，才能重编回原字节。 --- */
    {64, "66 6A 01", "push word 0x1", false},
    {64, "66 6A FF", "push word -0x1", false},
    {64, "66 68 01 00", "push strict word 0x1", false},
    {64, "66 68 34 12", "push word 0x1234", false},
    {32, "66 6A 01", "push word 0x1", false},
    {32, "66 68 01 00", "push strict word 0x1", false},
    {32, "66 68 34 12", "push word 0x1234", false},
    {16, "66 6A 01", "push dword 0x1", false},
    {16, "66 68 01 00 00 00", "push strict dword 0x1", false},
    {16, "66 68 78 56 34 12", "push dword 0x12345678", false},

    /* --- TC-066 G2：`SSE.W` 行与不带 W 的行同编码，REX.W 必须参与匹配
     *     （漏掉就永远选表里排在前面的 32 位行） --- */
    {64, "F3 0F B8 C3", "popcnt eax, ebx", false},
    {64, "F3 48 0F B8 C3", "popcnt rax, rbx", false},
    {64, "66 F3 0F B8 C3", "popcnt ax, bx", false},   /* TC-485: 0x66 before mandatory F3 */
    {64, "66 F2 0F 38 F1 C0", "crc32 eax, ax", false},/* 双强制前缀 66+F2 */
    {16, "0F C7 F0", "rdrand ax", false},             /* TC-485 / BUG-078 */
    {16, "66 0F C7 F0", "rdrand eax", false},
    {16, "F3 0F B8 C3", "popcnt ax, bx", false},
    {16, "66 F3 0F B8 C3", "popcnt eax, ebx", false},
    {32, "66 F3 0F B8 C3", "popcnt ax, bx", false},
    {16, "F2 0F 38 F1 C0", "crc32 eax, ax", false},
    {16, "66 F2 0F 38 F1 C0", "crc32 eax, eax", false},
    {64, "0F C7 08", "cmpxchg8b qword [rax]", false},
    {64, "48 0F C7 08", "cmpxchg16b [rax]", false},
    {64, "F0 48 0F C7 08", "lock cmpxchg16b [rax]", false},
    {64, "0F AE 20", "xsave [rax]", false},
    {64, "48 0F AE 20", "xsave64 [rax]", false},
    {64, "0F AE 00", "fxsave [rax]", false},
    {64, "48 0F AE 00", "fxsave64 [rax]", false},
    {64, "0F 38 F0 00", "movbe eax, dword [rax]", false},
    {64, "48 0F 38 F0 00", "movbe rax, qword [rax]", false},
    {64, "0F C7 F0", "rdrand eax", false},
    {64, "48 0F C7 F0", "rdrand rax", false},
    {64, "66 48 0F 3A 16 C8 02", "pextrq rax, xmm1, 0x2", false},
    {64, "66 48 0F 6E C0", "movq xmm0, rax", false},  /* 不是 movd */
    {64, "66 48 0F 7E C0", "movq rax, xmm0", false},
    {64, "F2 48 0F 2A C0", "cvtsi2sd xmm0, rax", false},
    {64, "F2 48 0F 2C C1", "cvttsd2si rax, xmm1", false},
    {64, "48 0F C3 08", "movnti qword [rax], rcx", false},

    /* --- TC-066 G3：F2/F3 既是重复前缀又是强制前缀 --- */
    {64, "F3 90", "pause", false},          /* 不是 rep nop */
    {64, "F3 A4", "rep movsb", false},
    {64, "F3 A6", "repe cmpsb", false},     /* cmps/scas 的重复前缀写作 repe */
    {64, "F2 A6", "repne cmpsb", false},
    {64, "F2 0F 38 F0 C0", "crc32 eax, al", false},
    {64, "F3 0F AE E8", "incsspd eax", false},
    /* mod=3 的 `movbe`（`0F 38 F0 /r` 只收内存）没有编码：退成 db。
     * 退化的粒度是「已读到的操作码字节」，ModRM 留给后一条——与既有
     * `db` 用例同口径。 */
    {64, "0F 38 F0", "db 0x0F, 0x38, 0xF0", true},

    /* --- TC-066 G5：64 位模式的操作数缺省尺寸是 64 --- */
    {64, "41 50", "push r8", false},
    {64, "41 58", "pop r8", false},
    {64, "41 FF 20", "jmp qword [r8]", false},
    {64, "41 FF 10", "call qword [r8]", false},

    /* --- TC-066 G6/G10：内存宽度词按类型词自己的宽度，不按目的 --- */
    {64, "48 0F B6 00", "movzx rax, byte [rax]", false},
    {64, "48 63 00", "movsx rax, dword [rax]", false},
    {64, "66 41 0F B6 00", "movzx ax, byte [r8]", false},
    {64, "66 0F 3A 14 00 02", "pextrb byte [rax], xmm0, 0x2", false},

    /* --- TC-066 G7/G11：FIXED 行不接受未内嵌的 REX / 0x66 --- */
    {64, "41 90", "xchg r8d, eax", false},  /* 不是 nop */
    {64, "48 90", "xchg rax, rax", false},
    {64, "66 90", "nop2", false},    /* TC-278：两字节 NOP（NASM 名 nop2） */
    {64, "9C", "pushf", false},
    {64, "66 9C", "pushfw", false},

    /* --- TC-066 G8：x87 的 WAIT 变体不吃 0x9B（它是一条独立的 fwait） --- */
    {64, "D9 30", "fnstenv [rax]", false},
    {64, "DD 38", "fnstsw word [rax]", false},

    /* --- TC-066 G9：长模式没有 `lfs r64` 的编码 --- */
    {64, "48 0F B4", "db 0x48, 0x0F, 0xB4", true},

    /* --- TC-066 G12：第二操作数是特殊寄存器（sreg/cr/dr/tr），以及
     *     「宽度由目的决定、源不参与共享」的 `rm16s` --- */
    {32, "0F 20 C0", "mov eax, cr0", false},
    {64, "0F 20 C0", "mov rax, cr0", false},   /* 64 位行是 D64，不发 REX.W */
    {64, "44 0F 20 C0", "mov rax, cr8", false},
    {64, "44 0F 22 C0", "mov cr8, rax", false},
    {32, "0F 21 C0", "mov eax, dr0", false},
    {64, "0F 21 C0", "mov rax, dr0", false},
    {32, "0F 24 D8", "mov eax, tr3", false},
    {32, "0F 26 D8", "mov tr3, eax", false},
    {32, "0F 24", "db 0x0F, 0x24", true},       /* tr0–tr2 不存在 */
    {32, "8E C0", "mov es, ax", false},        /* N66：位宽不改变编码 */
    {64, "8E 00", "mov es, word [rax]", false},
    {32, "63 CB", "arpl bx, cx", false},       /* N66 + N64 */
    {32, "63 08", "arpl word [eax], cx", false},
    {64, "63 C3", "movsxd eax, ebx", false},   /* TC-227：MOVSXD r32, r/m32 */
    {64, "67 63 03", "movsxd eax, dword [ebx]", false},
    {32, "0F 02 C3", "lar eax, bx", false},    /* 宽度由目的决定 */
    {64, "48 0F 02 C3", "lar rax, bx", false},
    {64, "0F 03 00", "lsl eax, word [rax]", false},

    /* --- TC-067：段寄存器传送的 32/64 位写出（ADR-0018 D3/D4 落地） --- */
    {64, "8C C0", "mov eax, es", false},       /* 不是 mov ax, es */
    {64, "48 8C C0", "mov rax, es", false},
    /* TC-068：内存目的恒 m16，`8C 00` / `48 8C 00` 是 tatum 汇编不出的
     * 编码（写 dword/qword 会被 `mem_w` 拒收），只能退 db——否则解成
     * `mov word [rax], es` 重编会多出 `66`。 */
    {64, "8C 00", "db 0x8C, 0x00", true},
    {64, "48 8C 00", "db 0x48, 0x8C, 0x00", true},

    /* --- TC-069：宽度可推断的内存操作数不再强制标注（ADR-0054 D7） ---
     * 汇编侧 `setz [rax]` / `fldcw [rax]` 现在直接可写；反汇编仍输出
     * 显式宽度（字节自描述），所以这一组要同时验往返。 */
    {64, "0F 94 00", "sete byte [rax]", true},
    {64, "0F 92 00", "setb byte [rax]", true},
    {64, "D9 28", "fldcw word [rax]", true},
    {64, "DD 38", "fnstsw word [rax]", true},
    /* 判据护栏：`/s` + 两侧宽度不等**不等于**「汇编不出」。这几个形式
     * 的宽度由 `F3` / 固定的 `m32`·`m64` 定，`gw` 不参与，往返正常；
     * 把宽度差的判据放宽到向量族会立刻在这里红。 */
    {64, "F3 0F 11 00", "movss dword [rax], xmm0", false},
    {64, "0F 7E 00", "movd dword [rax], mm0", false},
    {64, "0F 13 00", "movlps qword [rax], xmm0", false},
    {32, "8C C0", "mov eax, es", false},
    {64, "66 8C C0", "mov ax, es", false},
    {64, "8E E0", "mov fs, ax", false},        /* 8E 方向仍是 16 位源 */
    /* `N66` 形式的位宽不随 66 变：第二趟摘掉 66 的匹配是假匹配，
     * `66 8E C0` 重编会吐出 `8E C0`，只能退成 db。 */
    {64, "66 8E", "db 0x66, 0x8E", true},

    /* --- TC-066 收尾：`n1` 的立即数 1 编在操作码里，文本必须写出来 --- */
    {64, "48 D1 E0", "shl rax, 1", false},
    {64, "D0 C0", "rol al, 1", false},

    /* --- EVEX（62）：前缀位域、宽度、元组与装饰符 --- */
    {64, "62 F1 6C 48 58 CB", "vaddps zmm1, zmm2, zmm3", false},
    {64, "62 F1 6E 18 58 CB", "vaddss xmm1{rn-sae}, xmm2, xmm3", false},
    {64, "62 F1 6C 18 58 CB", "vaddps zmm1{rn-sae}, zmm2, zmm3", false},
    {64, "62 F1 ED C9 59 CB", "vmulpd zmm1{k1}{z}, zmm2, zmm3", false},
    {64, "62 F1 6C 18 5F CB", "vmaxps zmm1{sae}, zmm2, zmm3", false},
    /* LL = 11 只在 b = 1 时合法：此时 LL 是舍入码（11 = rz） */
    {64, "62 F1 6E 78 58 CB", "vaddss xmm1{rz-sae}, xmm2, xmm3", false},
    {64, "62 F1 6C 78 5E CB", "vdivps zmm1{rz-sae}, zmm2, zmm3", false},
    {64, "62 F1 FD F9 51 CA", "vsqrtpd zmm1{k1}{z}{rz-sae}, zmm2", false},
    {64, "62 F1 6C 48 C2 CB 00", "vcmpps k1, zmm2, zmm3, 0x0", false},
    {64, "62 F1 6C 18 C2 CB 08", "vcmpps k1{sae}, zmm2, zmm3, 0x8", false},
    {64, "62 F1 75 48 71 F2 03", "vpsllw zmm1, zmm2, 0x3", false}, /* NDD 组 */
    {64, "62 F1 75 49 71 F2 05", "vpsllw zmm1{k1}, zmm2, 0x5", false},
    {64, "62 F3 6D 48 25 CB 5A", "vpternlogd zmm1, zmm2, zmm3, 0x5a", false},

    /* --- 第五位：R̄' / X̄ / B̄' / V' 各一位 --- */
    {64, "62 A1 74 40 58 C2", "vaddps zmm16, zmm17, zmm18", false},
    {64, "62 01 0C 40 58 FD", "vaddps zmm31, zmm30, zmm29", false},
    {64, "62 A1 74 20 59 C2", "vmulps ymm16, ymm17, ymm18", false},

    /* --- 宽度随 LL：xmm/ymm/zmm，以及由类型词固定的窄化形式 --- */
    {64, "62 F2 6D 48 36 CB", "vpermd zmm1, zmm2, zmm3", false},
    {64, "62 F1 7E 48 6F 08", "vmovdqu32 zmm1, [rax]", false},
    {64, "62 F1 7F CA 6F 08", "vmovdqu8 zmm1{k2}{z}, [rax]", false},
    /* --- TC-224：EVEX move 的寄存器源（ADR-0164） --- */
    {64, "62 F1 7D 08 6F C1", "vmovdqa32 xmm0, xmm1", false},
    {64, "62 F1 FD 28 6F C1", "vmovdqa64 ymm0, ymm1", false},
    {64, "62 F1 7F 0A 6F C3", "vmovdqu8 xmm0{k2}, xmm3", false},
    {64, "62 F1 FF 48 6F C1", "vmovdqu16 zmm0, zmm1", false},
    {64, "62 F1 7E 28 6F C1", "vmovdqu32 ymm0, ymm1", false},
    {64, "62 F1 FE 08 6F C1", "vmovdqu64 xmm0, xmm1", false},
    /* --- TC-224：vpalignr EVEX 与可变计数移位（计数源 xmm/m128，disp8×16） --- */
    {64, "62 F3 75 48 0F C2 01", "vpalignr zmm0, zmm1, zmm2, 0x1", false},
    {64, "67 62 F3 75 C9 0F 00 01",
     "vpalignr zmm0{k1}{z}, zmm1, [eax], 0x1", false},
    {64, "62 F3 75 89 0F C2 01",
     "vpalignr xmm0{k1}{z}, xmm1, xmm2, 0x1", false},
    {64, "62 F1 F5 48 F3 C2", "vpsllq zmm0, zmm1, xmm2", false},
    {64, "62 F1 F5 48 D3 C4", "vpsrlq zmm0, zmm1, xmm4", false},
    {64, "62 F1 F5 48 E2 C3", "vpsraq zmm0, zmm1, xmm3", false},
    {64, "62 F1 F5 28 E2 C2", "vpsraq ymm0, ymm1, xmm2", false},
    {64, "62 F1 FD 08 E2 C1", "vpsraq xmm0, xmm0, xmm1", false},
    {64, "62 F1 F5 48 F3 40 01", "vpsllq zmm0, zmm1, [rax+0x10]", false},
    {64, "62 F1 F5 89 E2 C2", "vpsraq xmm0{k1}{z}, xmm1, xmm2", false},
    /* --- TC-225：SHA512 / SM3 / SM4（ADR-0165） --- */
    {64, "C4 E2 7F CC C1", "vsha512msg1 ymm0, xmm1", false},
    {64, "C4 E2 7F CD C1", "vsha512msg2 ymm0, ymm1", false},
    {64, "C4 E2 77 CB C2", "vsha512rnds2 ymm0, ymm1, xmm2", false},
    {64, "C4 E2 70 DA C2", "vsm3msg1 xmm0, xmm1, xmm2", false},
    {64, "C4 E2 71 DA C2", "vsm3msg2 xmm0, xmm1, xmm2", false},
    {64, "C4 E3 71 DE C2 01", "vsm3rnds2 xmm0, xmm1, xmm2, 0x1", false},
    {64, "C4 E2 72 DA C2", "vsm4key4 xmm0, xmm1, xmm2", false},
    {64, "C4 E2 76 DA C2", "vsm4key4 ymm0, ymm1, ymm2", false},
    {64, "C4 E2 73 DA C2", "vsm4rnds4 xmm0, xmm1, xmm2", false},
    {64, "C4 E2 77 DA C2", "vsm4rnds4 ymm0, ymm1, ymm2", false},
    {64, "C4 E2 76 DA 00", "vsm4key4 ymm0, ymm1, [rax]", false},
    {64, "C4 E2 72 DA 40 10", "vsm4key4 xmm0, xmm1, [rax+0x10]", false},
    {64, "C4 E2 77 DA 40 20", "vsm4rnds4 ymm0, ymm1, [rax+0x20]", false},
    {64, "C4 42 7F CC C1", "vsha512msg1 ymm8, xmm9", false},
    {64, "C4 C2 38 DA C7", "vsm3msg1 xmm0, xmm8, xmm15", false},
    {64, "C4 E3 71 DE C2 FF", "vsm3rnds2 xmm0, xmm1, xmm2, -0x1", false},
    /* --- TC-226：Intel RAO-INT（ADR-0166） --- */
    {64, "48 0F 38 FC 00", "aadd qword [rax], rax", false},
    {64, "67 0F 38 FC 00", "aadd dword [eax], eax", false},
    {64, "66 48 0F 38 FC 00", "aand qword [rax], rax", false},
    {64, "67 66 0F 38 FC 00", "aand dword [eax], eax", false},
    {64, "F2 48 0F 38 FC 00", "aor qword [rax], rax", false},
    {64, "67 F2 0F 38 FC 00", "aor dword [eax], eax", false},
    {64, "F3 48 0F 38 FC 00", "axor qword [rax], rax", false},
    {64, "67 F3 0F 38 FC 00", "axor dword [eax], eax", false},
    {64, "48 0F 38 FC 58 08", "aadd qword [rax+0x8], rbx", false},
    {64, "67 F3 0F 38 FC 48 10", "axor dword [eax+0x10], ecx", false},
    {64, "0F 38 FC 00", "aadd dword [rax], eax", false},
    {64, "66 0F 38 FC 00", "aand dword [rax], eax", false},

    /* --- disp8 × N 元组：TFV(64) / T64 / T4 --- */
    {64, "62 F1 6C 48 58 48 01", "vaddps zmm1, zmm2, [rax+0x40]", false},
    {64, "62 F1 6C 48 58 48 02", "vaddps zmm1, zmm2, [rax+0x80]", false},
    {64, "62 F1 7E 48 7F 48 01", "vmovdqu32 [rax+0x40], zmm1", false},

    /* --- 广播：{1to4}/{1to8}/{1to16} --- */
    {64, "62 F1 6C 18 58 08", "vaddps xmm1, xmm2, dword [rax]{1to4}", false},
    {64, "62 F1 6C 38 58 08", "vaddps ymm1, ymm2, dword [rax]{1to8}", false},
    {64, "62 F1 6C 58 58 08", "vaddps zmm1, zmm2, dword [rax]{1to16}", false},
    {64, "62 F1 ED 58 58 08", "vaddpd zmm1, zmm2, qword [rax]{1to8}", false},
    /* 半宽转换：数量取数据行的 BC<N>，不是「向量宽度 / 元素宽度」
     * （`zmm,m32bcst` 是 {1to8}，算出来会是 16） */
    {64, "62 F1 7E 58 E6 08", "vcvtdq2pd zmm1, dword [rax]{1to8}", false},
    {64, "62 F1 7E 38 7A 13", "vcvtudq2pd ymm2, dword [rbx]{1to4}", false},
    {64, "62 F1 7D 18 7A 19", "vcvttps2qq xmm3, dword [rcx]{1to2}", false},
    {64, "62 F1 FD 58 5A 22", "vcvtpd2ps ymm4, qword [rdx]{1to8}", false},
    {64, "62 F1 6C 5A C2 08 04",
     "vcmpps k1{k2}, zmm2, dword [rax]{1to16}, 0x4", false},

    /* --- 掩码落在内存目的（存储形式） --- */
    {64, "62 F1 7E 49 7F 08", "vmovdqu32 [rax]{k1}, zmm1", false},
    {64, "62 F2 7E 49 10 09", "vpmovuswb [rcx]{k1}, zmm1", false},
    /* 窄化存储：`xmm,zmm`（寄存器）与 `m128,zmm`（T16）同编码，靠字节裁决，
     * 元组错了位移就不对（1 × 16 = 0x10） */
    {64, "62 F2 7E 49 31 50 01", "vpmovdb [rax+0x10]{k1}, zmm2", false},
    {64, "62 F2 7E 29 31 50 01", "vpmovdb qword [rax+0x8]{k1}, ymm2", false},
    {64, "62 F2 7E 08 33 50 01", "vpmovdw qword [rax+0x8], xmm2", false},

    /* --- 二操作数与三操作数同编码：`vmovsd xmm,m64` 要占先 --- */
    {64, "62 F1 FF 89 10 48 01", "vmovsd xmm1{k1}{z}, qword [rax+0x8]", false},
    {64, "C5 FA 10 08", "vmovss xmm1, dword [rax]", false},

    /* --- VSIB（gather/scatter）：V' 是索引 bit4，index=4 也是真变址 --- */
    {64, "62 F2 7D 49 92 0C 90", "vgatherdps zmm1{k1}, [rax+zmm2*4]", false},
    {64, "62 F2 7D 4B A2 2C A1", "vscatterdps [rcx+zmm4*4]{k3}, zmm5", false},
    /* 无基址只有变址：SIB 已强制 disp32，位移 0 不写成 `+0x0` */
    {64, "62 F2 7D 09 92 0C 15 00  00 00 00",
     "vgatherdps xmm1{k1}, [xmm2]", false},
    {64, "62 F2 7D 0A A2 24 1D 00  00 00 00",
     "vscatterdps [xmm3]{k2}, xmm4", false},
    /* 预取形式：只有一个 VSIB 操作数，目的是 rm 自己 */
    {64, "62 F2 7D 49 C6 0C 10", "vgatherpf0dps [rax+zmm2]{k1}", false},
    {64, "62 B2 FD 47 C7 34 38", "vscatterpf1qpd [rax+zmm31]{k7}", false},

    /* --- 非法 EVEX：mm=0 / LL=11 / b 位无权限 → 前缀+操作码整体 db --- */
    {64, "62 F0 6C 48 58", "db 0x62, 0xF0, 0x6C, 0x48, 0x58", false},
    {64, "62 F1 6C 68 58", "db 0x62, 0xF1, 0x6C, 0x68, 0x58", false},

    /* --- 16/32 位模式下 62 不是 EVEX（长模式专有） --- */
    {32, "62", "db 0x62", false},

    /* --- 认不出就退化成 db（不静默跳过） --- */
    {64, "0F", "db 0x0F", false},
    {16, "D6", "salc", false},
    {64, "62", "db 0x62", false},

    /* --- TC-174 / ADR-0126：操作数即地址的三条指令 --- */
    {64, "67 F3 0F AE F0", "umonitor eax", false},
    {64, "F3 0F AE F0", "umonitor rax", false},
    {64, "F3 41 0F AE F0", "umonitor r8", false},
    {32, "F3 0F AE F0", "umonitor eax", false},
    {32, "67 F3 0F AE F0", "umonitor ax", false},
    {16, "F3 0F AE F0", "umonitor ax", false},
    {16, "67 F3 0F AE F0", "umonitor eax", false},
    {64, "66 0F 38 F8 03", "movdir64b rax, [rbx]", false},
    {64, "67 66 0F 38 F8 03", "movdir64b eax, [ebx]", false},
    {32, "66 0F 38 F8 03", "movdir64b eax, [ebx]", false},
    {32, "67 66 0F 38 F8 07", "movdir64b ax, [bx]", false},
    {16, "66 0F 38 F8 07", "movdir64b ax, [bx]", false},
    {64, "F2 0F 38 F8 03", "enqcmd rax, [rbx]", false},
    {64, "67 F2 0F 38 F8 03", "enqcmd eax, [ebx]", false},
    {32, "F2 0F 38 F8 03", "enqcmd eax, [ebx]", false},
    {16, "F2 0F 38 F8 07", "enqcmd ax, [bx]", false},
    {64, "F3 0F 38 F8 03", "enqcmds rax, [rbx]", false},
    {64, "67 F3 0F 38 F8 03", "enqcmds eax, [ebx]", false},

    /* --- TC-185 / ADR-0129：AVX-512 整数补口 --- */
    {64, "62 F1 F5 48 DB C2", "vpandq zmm0, zmm1, zmm2", false},
    {64, "62 F1 F5 58 DB 00", "vpandq zmm0, zmm1, qword [rax]{1to8}", false},
    {64, "62 F2 F5 48 8D C2", "vpermw zmm0, zmm1, zmm2", false},
    {64, "62 F2 7D 09 63 00", "vpcompressb [rax]{k1}, xmm0", false},
    {64, "62 F2 7D 89 63 C8", "vpcompressb xmm0{k1}{z}, xmm1", false},
    {64, "62 F2 FD 09 63 50 10", "vpcompressw [rax+0x20]{k1}, xmm2", false},
    {64, "62 F2 7D 89 62 40 10", "vpexpandb xmm0{k1}{z}, [rax+0x10]", false},
    {64, "62 F2 7D 08 54 C1", "vpopcntb xmm0, xmm1", false},
    {64, "62 F2 FD 48 55 C1", "vpopcntq zmm0, zmm1", false},
    {64, "62 F2 75 58 50 00", "vpdpbusd zmm0, zmm1, dword [rax]{1to16}",
     false},
    {64, "62 F3 F5 08 70 C2 03", "vpshldw xmm0, xmm1, xmm2, 0x3", false},
    {64, "62 F2 F5 08 73 C2", "vpshrdvq xmm0, xmm1, xmm2", false},
    {64, "62 F2 75 48 71 40 01", "vpshldvd zmm0, zmm1, [rax+0x40]", false},

    /* --- TC-186 / ADR-0130：AVX-512 浮点补口 --- */
    {64, "62 F3 75 48 18 C2 01", "vinsertf32x4 zmm0, zmm1, xmm2, 0x1",
     false},
    {64, "62 F3 75 48 18 40 01 01",
     "vinsertf32x4 zmm0, zmm1, [rax+0x10], 0x1", false},
    {64, "62 F3 75 48 1A 40 01 02",
     "vinsertf32x8 zmm0, zmm1, [rax+0x20], 0x2", false},
    {64, "62 F3 F5 48 1A C2 02", "vinsertf64x4 zmm0, zmm1, ymm2, 0x2",
     false},
    {64, "62 F3 F5 28 38 C2 01", "vinserti64x2 ymm0, ymm1, xmm2, 0x1",
     false},
    {64, "62 F3 7D 48 19 48 01 01", "vextractf32x4 [rax+0x10], zmm1, 0x1",
     false},
    {64, "62 F3 7D 48 1B 48 01 01", "vextractf32x8 [rax+0x20], zmm1, 0x1",
     false},
    {64, "62 F3 FD 28 39 C8 01", "vextracti64x2 xmm0, ymm1, 0x1", false},
    {64, "62 F3 FD 48 3B 48 01 01", "vextracti64x4 [rax+0x20], zmm1, 0x1",
     false},
    {64, "62 F3 75 58 54 40 10 03",
     "vfixupimmps zmm0, zmm1, dword [rax+0x40]{1to16}, 0x3", false},
    {64, "62 F3 F5 58 54 40 08 03",
     "vfixupimmpd zmm0, zmm1, qword [rax+0x40]{1to8}, 0x3", false},
    {64, "62 F2 75 08 4D 40 01",
     "vrcp14ss xmm0, xmm1, dword [rax+0x4]", false},
    {64, "62 F2 F5 08 4D 40 01",
     "vrcp14sd xmm0, xmm1, qword [rax+0x8]", false},
    {64, "62 F2 75 08 4F 40 08",
     "vrsqrt14ss xmm0, xmm1, dword [rax+0x20]", false},
    {64, "62 F2 F5 08 4F 40 08",
     "vrsqrt14sd xmm0, xmm1, qword [rax+0x40]", false},

    /* --- TC-187 / ADR-0131：AVX-512 标量浮点补口与 BUG-037 --- */
    {64, "62 F3 75 08 55 C2 03", "vfixupimmss xmm0, xmm1, xmm2, 0x3",
     false},
    {64, "62 F3 75 08 55 40 01 03",
     "vfixupimmss xmm0, xmm1, dword [rax+0x4], 0x3", false},
    {64, "62 F3 F5 08 55 40 08 03",
     "vfixupimmsd xmm0, xmm1, qword [rax+0x40], 0x3", false},
    {64, "62 F3 7D 08 67 CA 03", "vfpclassss k1, xmm2, 0x3", false},
    {64, "62 F3 FD 08 67 48 08 03",
     "vfpclasssd k1, qword [rax+0x40], 0x3", false},
    {64, "62 F3 75 08 27 C2 03", "vgetmantss xmm0, xmm1, xmm2, 0x3",
     false},
    {64, "62 F3 F5 08 27 40 08 03",
     "vgetmantsd xmm0, xmm1, qword [rax+0x40], 0x3", false},
    {64, "62 F2 F5 08 CB 40 01", "vrcp28sd xmm0, xmm1, qword [rax+0x8]",
     false},
    {64, "62 F2 F5 08 CD 40 08",
     "vrsqrt28sd xmm0, xmm1, qword [rax+0x40]", false},

    /* --- TC-188 / ADR-0132：VEX 修约与 EVEX 无符号转换 --- */
    {64, "C4 E3 71 0A C2 03", "vroundss xmm0, xmm1, xmm2, 0x3", false},
    {64, "C4 E3 71 0A 40 04 03",
     "vroundss xmm0, xmm1, dword [rax+0x4], 0x3", false},
    {64, "C4 E3 71 0B 40 08 03",
     "vroundsd xmm0, xmm1, qword [rax+0x8], 0x3", false},
    {64, "C4 E3 7D 08 C1 03", "vroundps ymm0, ymm1, 0x3", false},
    {64, "C4 E3 79 09 C1 03", "vroundpd xmm0, xmm1, 0x3", false},
    {64, "62 F1 7E 08 79 C0", "vcvtss2usi eax, xmm0", false},
    {64, "62 F1 FE 08 79 C0", "vcvtss2usi rax, xmm0", false},
    {64, "62 F1 7E 08 79 40 01",
     "vcvtss2usi eax, dword [rax+0x4]", false},
    {64, "62 F1 7F 08 79 40 08",
     "vcvtsd2usi eax, qword [rax+0x40]", false},
    {64, "62 F1 FF 08 79 C0", "vcvtsd2usi rax, xmm0", false},
    {64, "62 F1 7E 08 78 C0", "vcvttss2usi eax, xmm0", false},
    {64, "62 F1 7F 08 78 C0", "vcvttsd2usi eax, xmm0", false},
    {64, "62 F1 FF 08 78 C0", "vcvttsd2usi rax, xmm0", false},

    /* --- TC-189 / ADR-0133：EVEX map 5/6 与 AVX10 FP16/BF16 基础算术 --- */
    {64, "62 F5 6C 48 58 CB", "vaddph zmm1, zmm2, zmm3", false},
    {64, "62 F5 6C 28 58 CB", "vaddph ymm1, ymm2, ymm3", false},
    {64, "62 F5 6C 08 58 CB", "vaddph xmm1, xmm2, xmm3", false},
    {64, "62 A5 74 40 58 C2", "vaddph zmm16, zmm17, zmm18", false},
    {64, "62 F5 6C 58 58 08", "vaddph zmm1, zmm2, word [rax]{1to32}",
     false},
    {64, "62 F5 6C D9 58 08",
     "vaddph zmm1{k1}{z}, zmm2, word [rax]{1to32}", false},
    {64, "62 F5 6C 58 58 48 02",
     "vaddph zmm1, zmm2, word [rax+0x4]{1to32}", false},
    {64, "62 F5 6C 48 5C CB", "vsubph zmm1, zmm2, zmm3", false},
    {64, "62 F5 6C 48 59 CB", "vmulph zmm1, zmm2, zmm3", false},
    {64, "62 F5 6C 48 5E CB", "vdivph zmm1, zmm2, zmm3", false},
    {64, "62 F5 6C 48 5F CB", "vmaxph zmm1, zmm2, zmm3", false},
    {64, "62 F5 6C 18 5F CB", "vmaxph zmm1{sae}, zmm2, zmm3", false},
    {64, "62 F5 6C 48 5D CB", "vminph zmm1, zmm2, zmm3", false},
    {64, "62 F5 7C 48 51 CA", "vsqrtph zmm1, zmm2", false},
    {64, "62 F5 7C 58 51 08", "vsqrtph zmm1, word [rax]{1to32}", false},
    {64, "62 F5 7C 58 51 48 01",
     "vsqrtph zmm1, word [rax+0x2]{1to32}", false},
    {64, "62 F5 7C CA 51 CA", "vsqrtph zmm1{k2}{z}, zmm2", false},
    {64, "62 F5 6E 08 58 CB", "vaddsh xmm1, xmm2, xmm3", false},
    {64, "62 F5 6E 18 58 CB", "vaddsh xmm1{rn-sae}, xmm2, xmm3", false},
    {64, "62 A5 76 00 58 C2", "vaddsh xmm16, xmm17, xmm18", false},
    {64, "62 F5 6E 08 5C CB", "vsubsh xmm1, xmm2, xmm3", false},
    {64, "62 F5 6E 08 59 08", "vmulsh xmm1, xmm2, word [rax]", false},
    {64, "62 F5 6E 08 5E 48 02",
     "vdivsh xmm1, xmm2, word [rax+0x4]", false},
    {64, "62 F5 6E 18 5F CB", "vmaxsh xmm1{sae}, xmm2, xmm3", false},
    {64, "62 F5 6E 08 5D CB", "vminsh xmm1, xmm2, xmm3", false},
    {64, "62 F5 6E 08 51 CB", "vsqrtsh xmm1, xmm2, xmm3", false},
    {64, "62 F5 6E 08 51 48 01",
     "vsqrtsh xmm1, xmm2, word [rax+0x2]", false},
    {64, "62 F2 6E 48 52 CB", "vdpbf16ps zmm1, zmm2, zmm3", false},
    {64, "62 F2 6E 58 52 08",
     "vdpbf16ps zmm1, zmm2, dword [rax]{1to16}", false},
    {64, "62 F2 6E C9 52 CB", "vdpbf16ps zmm1{k1}{z}, zmm2, zmm3", false},
    {64, "62 F2 6E 28 52 CB", "vdpbf16ps ymm1, ymm2, ymm3", false},
    {64, "62 F2 6E 08 52 CB", "vdpbf16ps xmm1, xmm2, xmm3", false},
    /* TC-190 / ADR-0134：AVX512-FP16 向量转换（22 个助记符 / 132 个形式） */
        {64, "62 F6 7D 08 13 C1", "vcvtph2psx xmm0, xmm1", false},
        {64, "62 F6 7D 18 13 00", "vcvtph2psx xmm0, word [rax]{1to4}", false},
        {64, "62 F6 7D 28 13 C1", "vcvtph2psx ymm0, xmm1", false},
        {64, "62 F6 7D 38 13 00", "vcvtph2psx ymm0, word [rax]{1to8}", false},
        {64, "62 F6 7D 18 13 C1", "vcvtph2psx zmm0{sae}, ymm1", false},
        {64, "62 F6 7D 58 13 00", "vcvtph2psx zmm0, word [rax]{1to16}", false},
        {64, "62 F5 7D 08 5B C1", "vcvtph2dq xmm0, xmm1", false},
        {64, "62 F5 7D 18 5B 00", "vcvtph2dq xmm0, word [rax]{1to4}", false},
        {64, "62 F5 7D 28 5B C1", "vcvtph2dq ymm0, xmm1", false},
        {64, "62 F5 7D 38 5B 00", "vcvtph2dq ymm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 18 5B C1", "vcvtph2dq zmm0{rn-sae}, ymm1", false},
        {64, "62 F5 7D 58 5B 00", "vcvtph2dq zmm0, word [rax]{1to16}", false},
        {64, "62 F5 7C 08 79 C1", "vcvtph2udq xmm0, xmm1", false},
        {64, "62 F5 7C 18 79 00", "vcvtph2udq xmm0, word [rax]{1to4}", false},
        {64, "62 F5 7C 28 79 C1", "vcvtph2udq ymm0, xmm1", false},
        {64, "62 F5 7C 38 79 00", "vcvtph2udq ymm0, word [rax]{1to8}", false},
        {64, "62 F5 7C 18 79 C1", "vcvtph2udq zmm0{rn-sae}, ymm1", false},
        {64, "62 F5 7C 58 79 00", "vcvtph2udq zmm0, word [rax]{1to16}", false},
        {64, "62 F5 7E 08 5B C1", "vcvttph2dq xmm0, xmm1", false},
        {64, "62 F5 7E 18 5B 00", "vcvttph2dq xmm0, word [rax]{1to4}", false},
        {64, "62 F5 7E 28 5B C1", "vcvttph2dq ymm0, xmm1", false},
        {64, "62 F5 7E 38 5B 00", "vcvttph2dq ymm0, word [rax]{1to8}", false},
        {64, "62 F5 7E 18 5B C1", "vcvttph2dq zmm0{sae}, ymm1", false},
        {64, "62 F5 7E 58 5B 00", "vcvttph2dq zmm0, word [rax]{1to16}", false},
        {64, "62 F5 7C 08 78 C1", "vcvttph2udq xmm0, xmm1", false},
        {64, "62 F5 7C 18 78 00", "vcvttph2udq xmm0, word [rax]{1to4}", false},
        {64, "62 F5 7C 28 78 C1", "vcvttph2udq ymm0, xmm1", false},
        {64, "62 F5 7C 38 78 00", "vcvttph2udq ymm0, word [rax]{1to8}", false},
        {64, "62 F5 7C 18 78 C1", "vcvttph2udq zmm0{sae}, ymm1", false},
        {64, "62 F5 7C 58 78 00", "vcvttph2udq zmm0, word [rax]{1to16}", false},
        {64, "62 F5 7C 08 5A C1", "vcvtph2pd xmm0, xmm1", false},
        {64, "62 F5 7C 18 5A 00", "vcvtph2pd xmm0, word [rax]{1to2}", false},
        {64, "62 F5 7C 28 5A C1", "vcvtph2pd ymm0, xmm1", false},
        {64, "62 F5 7C 38 5A 00", "vcvtph2pd ymm0, word [rax]{1to4}", false},
        {64, "62 F5 7C 18 5A C1", "vcvtph2pd zmm0{sae}, xmm1", false},
        {64, "62 F5 7C 58 5A 00", "vcvtph2pd zmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 08 7B C1", "vcvtph2qq xmm0, xmm1", false},
        {64, "62 F5 7D 18 7B 00", "vcvtph2qq xmm0, word [rax]{1to2}", false},
        {64, "62 F5 7D 28 7B C1", "vcvtph2qq ymm0, xmm1", false},
        {64, "62 F5 7D 38 7B 00", "vcvtph2qq ymm0, word [rax]{1to4}", false},
        {64, "62 F5 7D 18 7B C1", "vcvtph2qq zmm0{rn-sae}, xmm1", false},
        {64, "62 F5 7D 58 7B 00", "vcvtph2qq zmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 08 79 C1", "vcvtph2uqq xmm0, xmm1", false},
        {64, "62 F5 7D 18 79 00", "vcvtph2uqq xmm0, word [rax]{1to2}", false},
        {64, "62 F5 7D 28 79 C1", "vcvtph2uqq ymm0, xmm1", false},
        {64, "62 F5 7D 38 79 00", "vcvtph2uqq ymm0, word [rax]{1to4}", false},
        {64, "62 F5 7D 18 79 C1", "vcvtph2uqq zmm0{rn-sae}, xmm1", false},
        {64, "62 F5 7D 58 79 00", "vcvtph2uqq zmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 08 7A C1", "vcvttph2qq xmm0, xmm1", false},
        {64, "62 F5 7D 18 7A 00", "vcvttph2qq xmm0, word [rax]{1to2}", false},
        {64, "62 F5 7D 28 7A C1", "vcvttph2qq ymm0, xmm1", false},
        {64, "62 F5 7D 38 7A 00", "vcvttph2qq ymm0, word [rax]{1to4}", false},
        {64, "62 F5 7D 18 7A C1", "vcvttph2qq zmm0{sae}, xmm1", false},
        {64, "62 F5 7D 58 7A 00", "vcvttph2qq zmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 08 78 C1", "vcvttph2uqq xmm0, xmm1", false},
        {64, "62 F5 7D 18 78 00", "vcvttph2uqq xmm0, word [rax]{1to2}", false},
        {64, "62 F5 7D 28 78 C1", "vcvttph2uqq ymm0, xmm1", false},
        {64, "62 F5 7D 38 78 00", "vcvttph2uqq ymm0, word [rax]{1to4}", false},
        {64, "62 F5 7D 18 78 C1", "vcvttph2uqq zmm0{sae}, xmm1", false},
        {64, "62 F5 7D 58 78 00", "vcvttph2uqq zmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 08 7D C1", "vcvtph2w xmm0, xmm1", false},
        {64, "62 F5 7D 18 7D 00", "vcvtph2w xmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 28 7D C1", "vcvtph2w ymm0, ymm1", false},
        {64, "62 F5 7D 38 7D 00", "vcvtph2w ymm0, word [rax]{1to16}", false},
        {64, "62 F5 7D 18 7D C1", "vcvtph2w zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7D 58 7D 00", "vcvtph2w zmm0, word [rax]{1to32}", false},
        {64, "62 F5 7C 08 7D C1", "vcvtph2uw xmm0, xmm1", false},
        {64, "62 F5 7C 18 7D 00", "vcvtph2uw xmm0, word [rax]{1to8}", false},
        {64, "62 F5 7C 28 7D C1", "vcvtph2uw ymm0, ymm1", false},
        {64, "62 F5 7C 38 7D 00", "vcvtph2uw ymm0, word [rax]{1to16}", false},
        {64, "62 F5 7C 18 7D C1", "vcvtph2uw zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7C 58 7D 00", "vcvtph2uw zmm0, word [rax]{1to32}", false},
        {64, "62 F5 7E 08 7D C1", "vcvtw2ph xmm0, xmm1", false},
        {64, "62 F5 7E 18 7D 00", "vcvtw2ph xmm0, word [rax]{1to8}", false},
        {64, "62 F5 7E 28 7D C1", "vcvtw2ph ymm0, ymm1", false},
        {64, "62 F5 7E 38 7D 00", "vcvtw2ph ymm0, word [rax]{1to16}", false},
        {64, "62 F5 7E 18 7D C1", "vcvtw2ph zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7E 58 7D 00", "vcvtw2ph zmm0, word [rax]{1to32}", false},
        {64, "62 F5 7F 08 7D C1", "vcvtuw2ph xmm0, xmm1", false},
        {64, "62 F5 7F 18 7D 00", "vcvtuw2ph xmm0, word [rax]{1to8}", false},
        {64, "62 F5 7F 28 7D C1", "vcvtuw2ph ymm0, ymm1", false},
        {64, "62 F5 7F 38 7D 00", "vcvtuw2ph ymm0, word [rax]{1to16}", false},
        {64, "62 F5 7F 18 7D C1", "vcvtuw2ph zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7F 58 7D 00", "vcvtuw2ph zmm0, word [rax]{1to32}", false},
        {64, "62 F5 7D 08 7C C1", "vcvttph2w xmm0, xmm1", false},
        {64, "62 F5 7D 18 7C 00", "vcvttph2w xmm0, word [rax]{1to8}", false},
        {64, "62 F5 7D 28 7C C1", "vcvttph2w ymm0, ymm1", false},
        {64, "62 F5 7D 38 7C 00", "vcvttph2w ymm0, word [rax]{1to16}", false},
        {64, "62 F5 7D 18 7C C1", "vcvttph2w zmm0{sae}, zmm1", false},
        {64, "62 F5 7D 58 7C 00", "vcvttph2w zmm0, word [rax]{1to32}", false},
        {64, "62 F5 7C 08 7C C1", "vcvttph2uw xmm0, xmm1", false},
        {64, "62 F5 7C 18 7C 00", "vcvttph2uw xmm0, word [rax]{1to8}", false},
        {64, "62 F5 7C 28 7C C1", "vcvttph2uw ymm0, ymm1", false},
        {64, "62 F5 7C 38 7C 00", "vcvttph2uw ymm0, word [rax]{1to16}", false},
        {64, "62 F5 7C 18 7C C1", "vcvttph2uw zmm0{sae}, zmm1", false},
        {64, "62 F5 7C 58 7C 00", "vcvttph2uw zmm0, word [rax]{1to32}", false},
        {64, "62 F5 7D 08 1D C1", "vcvtps2phx xmm0, xmm1", false},
        {64, "62 F5 7D 18 1D 00", "vcvtps2phx xmm0, dword [rax]{1to4}", false},
        {64, "62 F5 7D 28 1D C1", "vcvtps2phx xmm0, ymm1", false},
        {64, "62 F5 7D 38 1D 00", "vcvtps2phx xmm0, dword [rax]{1to8}", false},
        {64, "62 F5 7D 18 1D C1", "vcvtps2phx ymm0{rn-sae}, zmm1", false},
        {64, "62 F5 7D 58 1D 00", "vcvtps2phx ymm0, dword [rax]{1to16}", false},
        {64, "62 F5 7C 08 5B C1", "vcvtdq2ph xmm0, xmm1", false},
        {64, "62 F5 7C 18 5B 00", "vcvtdq2ph xmm0, dword [rax]{1to4}", false},
        {64, "62 F5 7C 28 5B C1", "vcvtdq2ph xmm0, ymm1", false},
        {64, "62 F5 7C 38 5B 00", "vcvtdq2ph xmm0, dword [rax]{1to8}", false},
        {64, "62 F5 7C 18 5B C1", "vcvtdq2ph ymm0{rn-sae}, zmm1", false},
        {64, "62 F5 7C 58 5B 00", "vcvtdq2ph ymm0, dword [rax]{1to16}", false},
        {64, "62 F5 7F 08 7A C1", "vcvtudq2ph xmm0, xmm1", false},
        {64, "62 F5 7F 18 7A 00", "vcvtudq2ph xmm0, dword [rax]{1to4}", false},
        {64, "62 F5 7F 28 7A C1", "vcvtudq2ph xmm0, ymm1", false},
        {64, "62 F5 7F 38 7A 00", "vcvtudq2ph xmm0, dword [rax]{1to8}", false},
        {64, "62 F5 7F 18 7A C1", "vcvtudq2ph ymm0{rn-sae}, zmm1", false},
        {64, "62 F5 7F 58 7A 00", "vcvtudq2ph ymm0, dword [rax]{1to16}", false},
        {64, "62 F5 FD 08 5A C1", "vcvtpd2ph xmm0, xmm1", false},
        {64, "62 F5 FD 18 5A 00", "vcvtpd2ph xmm0, qword [rax]{1to2}", false},
        {64, "62 F5 FD 28 5A C1", "vcvtpd2ph xmm0, ymm1", false},
        {64, "62 F5 FD 38 5A 00", "vcvtpd2ph xmm0, qword [rax]{1to4}", false},
        {64, "62 F5 FD 18 5A C1", "vcvtpd2ph xmm0{rn-sae}, zmm1", false},
        {64, "62 F5 FD 58 5A 00", "vcvtpd2ph xmm0, qword [rax]{1to8}", false},
        {64, "62 F5 FC 08 5B C1", "vcvtqq2ph xmm0, xmm1", false},
        {64, "62 F5 FC 18 5B 00", "vcvtqq2ph xmm0, qword [rax]{1to2}", false},
        {64, "62 F5 FC 28 5B C1", "vcvtqq2ph xmm0, ymm1", false},
        {64, "62 F5 FC 38 5B 00", "vcvtqq2ph xmm0, qword [rax]{1to4}", false},
        {64, "62 F5 FC 18 5B C1", "vcvtqq2ph xmm0{rn-sae}, zmm1", false},
        {64, "62 F5 FC 58 5B 00", "vcvtqq2ph xmm0, qword [rax]{1to8}", false},
        {64, "62 F5 FF 08 7A C1", "vcvtuqq2ph xmm0, xmm1", false},
        {64, "62 F5 FF 18 7A 00", "vcvtuqq2ph xmm0, qword [rax]{1to2}", false},
        {64, "62 F5 FF 28 7A C1", "vcvtuqq2ph xmm0, ymm1", false},
        {64, "62 F5 FF 38 7A 00", "vcvtuqq2ph xmm0, qword [rax]{1to4}", false},
        {64, "62 F5 FF 18 7A C1", "vcvtuqq2ph xmm0{rn-sae}, zmm1", false},
    /* TC-191 / ADR-0134：AVX512-FP16 FMA（30 个助记符 / 48 个形式） */
        {64, "62 F6 75 18 98 C2", "vfmadd132ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 98 00", "vfmadd132ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 9A C2", "vfmsub132ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 9A 00", "vfmsub132ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 9C C2", "vfnmadd132ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 9C 00", "vfnmadd132ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 9E C2", "vfnmsub132ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 9E 00", "vfnmsub132ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 96 C2", "vfmaddsub132ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 96 00", "vfmaddsub132ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 97 C2", "vfmsubadd132ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 97 00", "vfmsubadd132ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 99 C2", "vfmadd132sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 9B C2", "vfmsub132sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 9D C2", "vfnmadd132sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 9F C2", "vfnmsub132sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 A8 C2", "vfmadd213ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 A8 00", "vfmadd213ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 AA C2", "vfmsub213ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 AA 00", "vfmsub213ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 AC C2", "vfnmadd213ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 AC 00", "vfnmadd213ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 AE C2", "vfnmsub213ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 AE 00", "vfnmsub213ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 A6 C2", "vfmaddsub213ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 A6 00", "vfmaddsub213ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 A7 C2", "vfmsubadd213ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 A7 00", "vfmsubadd213ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 A9 C2", "vfmadd213sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 AB C2", "vfmsub213sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 AD C2", "vfnmadd213sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 AF C2", "vfnmsub213sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 B8 C2", "vfmadd231ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 B8 00", "vfmadd231ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 BA C2", "vfmsub231ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 BA 00", "vfmsub231ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 BC C2", "vfnmadd231ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 BC 00", "vfnmadd231ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 BE C2", "vfnmsub231ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 BE 00", "vfnmsub231ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 B6 C2", "vfmaddsub231ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 B6 00", "vfmaddsub231ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 B7 C2", "vfmsubadd231ph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 58 B7 00", "vfmsubadd231ph zmm0, zmm1, word [rax]{1to32}", false},
        {64, "62 F6 75 18 B9 C2", "vfmadd231sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 BB C2", "vfmsub231sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 BD C2", "vfnmadd231sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F6 75 18 BF C2", "vfnmsub231sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F5 FF 58 7A 00", "vcvtuqq2ph xmm0, qword [rax]{1to8}", false},
    /* TC-192 / ADR-0135：AVX512-FP16 标量转换（10 个助记符 / 20 个形式） */
        {64, "62 F6 74 08 13 C2", "vcvtsh2ss xmm0, xmm1, xmm2", false},
        {64, "62 F6 74 09 13 C2", "vcvtsh2ss xmm0{k1}, xmm1, xmm2", false},
        {64, "62 F6 74 18 13 C2", "vcvtsh2ss xmm0{sae}, xmm1, xmm2", false},
        {64, "62 F6 74 08 13 00", "vcvtsh2ss xmm0, xmm1, word [rax]", false},
        {64, "62 F5 74 18 1D C2", "vcvtss2sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F5 74 08 1D 00", "vcvtss2sh xmm0, xmm1, dword [rax]", false},
        {64, "62 F5 74 08 1D 40 01", "vcvtss2sh xmm0, xmm1, dword [rax+0x4]", false},
        {64, "62 F5 76 18 5A C2", "vcvtsh2sd xmm0{sae}, xmm1, xmm2", false},
        {64, "62 F5 76 08 5A 00", "vcvtsh2sd xmm0, xmm1, word [rax]", false},
        {64, "62 F5 F7 18 5A C2", "vcvtsd2sh xmm0{rn-sae}, xmm1, xmm2", false},
        {64, "62 F5 F7 08 5A 00", "vcvtsd2sh xmm0, xmm1, qword [rax]", false},
        {64, "62 F5 7E 18 2D C1", "vcvtsh2si eax{rn-sae}, xmm1", false},
        {64, "62 F5 FE 18 2D C1", "vcvtsh2si rax{rn-sae}, xmm1", false},
        {64, "62 F5 7E 18 79 C1", "vcvtsh2usi eax{rn-sae}, xmm1", false},
        {64, "62 F5 FE 18 79 C1", "vcvtsh2usi rax{rn-sae}, xmm1", false},
        {64, "62 F5 7E 18 2C C1", "vcvttsh2si eax{sae}, xmm1", false},
        {64, "62 F5 FE 18 2C C1", "vcvttsh2si rax{sae}, xmm1", false},
        {64, "62 F5 7E 18 78 C1", "vcvttsh2usi eax{sae}, xmm1", false},
        {64, "62 F5 FE 18 78 C1", "vcvttsh2usi rax{sae}, xmm1", false},
        {64, "62 F5 76 08 2A C0", "vcvtsi2sh xmm0, xmm1, eax", false},
        {64, "62 F5 F6 18 2A C0", "vcvtsi2sh xmm0{rn-sae}, xmm1, rax", false},
        {64, "62 F5 76 08 2A 00", "vcvtsi2sh xmm0, xmm1, dword [rax]", false},
        {64, "62 F5 76 08 7B C0", "vcvtusi2sh xmm0, xmm1, eax", false},
        {64, "62 F5 F6 18 7B C0", "vcvtusi2sh xmm0{rn-sae}, xmm1, rax", false},
    /* TC-193 / ADR-0136：AVX10.1/10.2 FP16/FP8 转换（26 助记符代表） */
        {64, "62 F2 75 48 67 C2", "vcvt2ps2phx zmm0, zmm1, zmm2", false},
        {64, "62 F5 7F 48 1E C1", "vcvthf82ph zmm0, ymm1", false},
        {64, "62 F5 7E 48 18 C1", "vcvtph2hf8 ymm0, zmm1", false},
        {64, "62 F5 7E 48 1B C1", "vcvtph2hf8s ymm0, zmm1", false},
        {64, "62 F2 7E 48 74 C1", "vcvtph2bf8 ymm0, zmm1", false},
        {64, "62 F5 7E 48 74 C1", "vcvtph2bf8s ymm0, zmm1", false},
        {64, "62 F5 77 48 18 C2", "vcvt2ph2hf8 zmm0, zmm1, zmm2", false},
        {64, "62 F5 77 48 1B C2", "vcvt2ph2hf8s zmm0, zmm1, zmm2", false},
        {64, "62 F2 77 48 74 C2", "vcvt2ph2bf8 zmm0, zmm1, zmm2", false},
        {64, "62 F5 77 48 74 C2", "vcvt2ph2bf8s zmm0, zmm1, zmm2", false},
        {64, "62 F5 74 48 18 C2", "vcvtbiasph2hf8 ymm0, zmm1, zmm2", false},
        {64, "62 F5 74 48 1B C2", "vcvtbiasph2hf8s ymm0, zmm1, zmm2", false},
        {64, "62 F2 74 48 74 C2", "vcvtbiasph2bf8 ymm0, zmm1, zmm2", false},
        {64, "62 F5 74 48 74 C2", "vcvtbiasph2bf8s ymm0, zmm1, zmm2", false},
        {64, "62 F5 7C 18 69 C1", "vcvtph2ibs zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7C 18 6B C1", "vcvtph2iubs zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7C 18 68 C1", "vcvttph2ibs zmm0{sae}, zmm1", false},
        {64, "62 F5 7C 18 6A C1", "vcvttph2iubs zmm0{sae}, zmm1", false},
        {64, "62 F5 7D 18 69 C1", "vcvtps2ibs zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7D 18 6B C1", "vcvtps2iubs zmm0{rn-sae}, zmm1", false},
        {64, "62 F5 7D 18 68 C1", "vcvttps2ibs zmm0{sae}, zmm1", false},
        {64, "62 F5 7D 18 6A C1", "vcvttps2iubs zmm0{sae}, zmm1", false},
        {64, "62 F5 7F 48 69 C1", "vcvtbf162ibs zmm0, zmm1", false},
        {64, "62 F5 7F 48 6B C1", "vcvtbf162iubs zmm0, zmm1", false},
        {64, "62 F5 7F 48 68 C1", "vcvttbf162ibs zmm0, zmm1", false},
        {64, "62 F5 7F 48 6A C1", "vcvttbf162iubs zmm0, zmm1", false},
    /* TC-194 / ADR-0137：AVX512-BF16 转换与 AVX-NE-CONVERT（8 助记符代表） */
        {64, "62 F2 77 48 72 C2", "vcvtne2ps2bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F2 77 58 72 40 10",
         "vcvtne2ps2bf16 zmm0, zmm1, dword [rax+0x40]{1to16}", false},
        {64, "62 F2 77 C9 72 C2",
         "vcvtne2ps2bf16 zmm0{k1}{z}, zmm1, zmm2", false},
        {64, "62 F2 7E 08 72 C1", "vcvtneps2bf16 xmm0, xmm1", false},
        {64, "62 F2 7E 48 72 C1", "vcvtneps2bf16 ymm0, zmm1", false},
        {64, "62 F2 7E 38 72 40 10",
         "vcvtneps2bf16 xmm0, dword [rax+0x40]{1to8}", false},
        {64, "62 F2 7E C9 72 C1", "vcvtneps2bf16 ymm0{k1}{z}, zmm1", false},
        {64, "C4 E2 7A B0 00", "vcvtneebf162ps xmm0, [rax]", false},
        {64, "C4 E2 7F B0 00", "vcvtneobf162ps ymm0, [rax]", false},
        {64, "C4 E2 79 B0 00", "vcvtneeph2ps xmm0, [rax]", false},
        {64, "C4 E2 7C B0 00", "vcvtneoph2ps ymm0, [rax]", false},
        {64, "C4 E2 7A B1 00", "vbcstnebf162ps xmm0, word [rax]", false},
        {64, "C4 E2 7D B1 00", "vbcstnesh2ps ymm0, word [rax]", false},
    /* TC-195 / ADR-0138：AVX10.2 浮点非转换（45 助记符代表 + 装饰符） */
        {64, "62 F5 75 48 58 C2", "vaddbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F5 75 48 5C C2", "vsubbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F5 75 48 59 C2", "vmulbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F5 75 48 5E C2", "vdivbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F5 75 48 5F C2", "vmaxbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F5 75 48 5D C2", "vminbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F3 77 48 52 C2 01",
         "vminmaxbf16 zmm0, zmm1, zmm2, 0x1", false},
        {64, "62 F5 7D 48 51 C1", "vsqrtbf16 zmm0, zmm1", false},
        {64, "62 F6 74 48 2C C2", "vscalefbf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 7C 48 42 C1", "vgetexpbf16 zmm0, zmm1", false},
        {64, "62 F3 7F 48 26 C1 01",
         "vgetmantbf16 zmm0, zmm1, 0x1", false},
        {64, "62 F6 7C 48 4C C1", "vrcpbf16 zmm0, zmm1", false},
        {64, "62 F6 7C 48 4E C1", "vrsqrtbf16 zmm0, zmm1", false},
        {64, "62 F3 7F 48 56 C1 01",
         "vreducebf16 zmm0, zmm1, 0x1", false},
        {64, "62 F3 7F 48 08 C1 01",
         "vrndscalebf16 zmm0, zmm1, 0x1", false},
        {64, "62 F3 7F 48 66 C8 01",
         "vfpclassbf16 k1, zmm0, 0x1", false},
        {64, "62 F3 7F 48 C2 C9 00",
         "vcmpbf16 k1, zmm0, zmm1, 0x0", false},
        {64, "62 F5 7D 08 2F C1", "vcomisbf16 xmm0, xmm1", false},
        {64, "62 F6 74 48 98 C2", "vfmadd132bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 A8 C2", "vfmadd213bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 B8 C2", "vfmadd231bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 9A C2", "vfmsub132bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 AA C2", "vfmsub213bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 BA C2", "vfmsub231bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 9C C2", "vfnmadd132bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 AC C2", "vfnmadd213bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 BC C2", "vfnmadd231bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 9E C2", "vfnmsub132bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 AE C2", "vfnmsub213bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F6 74 48 BE C2", "vfnmsub231bf16 zmm0, zmm1, zmm2", false},
        {64, "62 F3 75 48 52 C2 01",
         "vminmaxps zmm0, zmm1, zmm2, 0x1", false},
        {64, "62 F3 F5 48 52 C2 01",
         "vminmaxpd zmm0, zmm1, zmm2, 0x1", false},
        {64, "62 F3 74 48 52 C2 01",
         "vminmaxph zmm0, zmm1, zmm2, 0x1", false},
        {64, "62 F3 75 08 53 C2 01",
         "vminmaxss xmm0, xmm1, xmm2, 0x1", false},
        {64, "62 F3 F5 08 53 C2 01",
         "vminmaxsd xmm0, xmm1, xmm2, 0x1", false},
        {64, "62 F3 74 08 53 C2 01",
         "vminmaxsh xmm0, xmm1, xmm2, 0x1", false},
        {64, "62 F1 7E 08 2F C1", "vcomxss xmm0, xmm1", false},
        {64, "62 F1 7E 08 2E C1", "vucomxss xmm0, xmm1", false},
        {64, "62 F1 FF 08 2F C1", "vcomxsd xmm0, xmm1", false},
        {64, "62 F1 FF 08 2E C1", "vucomxsd xmm0, xmm1", false},
        {64, "62 F5 7E 08 2F C1", "vcomxsh xmm0, xmm1", false},
        {64, "62 F5 7E 08 2E C1", "vucomxsh xmm0, xmm1", false},
        {64, "62 F5 75 D9 58 00",
         "vaddbf16 zmm0{k1}{z}, zmm1, word [rax]{1to32}", false},
        {64, "62 F5 75 58 58 40 20",
         "vaddbf16 zmm0, zmm1, word [rax+0x40]{1to32}", false},
        {64, "62 F3 7F 58 66 08 01",
         "vfpclassbf16 k1, word [rax]{1to32}, 0x1", false},
        {64, "62 F3 75 18 52 C2 01",
         "vminmaxps zmm0{sae}, zmm1, zmm2, 0x1", false},
        {64, "62 F3 74 18 53 C2 01",
         "vminmaxsh xmm0{sae}, xmm1, xmm2, 0x1", false},
        {64, "62 F1 7E 18 2F C1", "vcomxss xmm0{sae}, xmm1", false},
        {64, "62 F5 7D 08 2F 00", "vcomisbf16 xmm0, word [rax]", false},
    /* TC-196 / ADR-0139：AVX10.2 整数 VNNI 与媒体（14 助记符代表 + 装饰符） */
        {64, "62 F2 77 48 50 C2", "vpdpbssd zmm0, zmm1, zmm2", false},
        {64, "62 F2 77 08 50 C2", "vpdpbssd xmm0, xmm1, xmm2", false},
        {64, "62 F2 77 28 50 C2", "vpdpbssd ymm0, ymm1, ymm2", false},
        {64, "62 F2 77 D9 50 00",
         "vpdpbssd zmm0{k1}{z}, zmm1, dword [rax]{1to16}", false},
        {64, "62 F2 77 58 50 40 10",
         "vpdpbssd zmm0, zmm1, dword [rax+0x40]{1to16}", false},
        {64, "62 F2 77 48 51 C2", "vpdpbssds zmm0, zmm1, zmm2", false},
        {64, "62 F2 76 48 50 C2", "vpdpbsud zmm0, zmm1, zmm2", false},
        {64, "62 F2 76 48 51 C2", "vpdpbsuds zmm0, zmm1, zmm2", false},
        {64, "62 F2 74 48 50 C2", "vpdpbuud zmm0, zmm1, zmm2", false},
        {64, "62 F2 74 48 51 C2", "vpdpbuuds zmm0, zmm1, zmm2", false},
        {64, "62 F2 76 48 D2 C2", "vpdpwsud zmm0, zmm1, zmm2", false},
        {64, "62 F2 76 48 D3 C2", "vpdpwsuds zmm0, zmm1, zmm2", false},
        {64, "62 F2 75 48 D2 C2", "vpdpwusd zmm0, zmm1, zmm2", false},
        {64, "62 F2 75 48 D3 C2", "vpdpwusds zmm0, zmm1, zmm2", false},
        {64, "62 F2 74 48 D2 C2", "vpdpwuud zmm0, zmm1, zmm2", false},
        {64, "62 F2 74 48 D3 C2", "vpdpwuuds zmm0, zmm1, zmm2", false},
        {64, "62 F2 74 48 52 C2", "vdpphps zmm0, zmm1, zmm2", false},
        {64, "62 F2 74 C9 52 C2", "vdpphps zmm0{k1}{z}, zmm1, zmm2", false},
        {64, "62 F2 74 08 52 C2", "vdpphps xmm0, xmm1, xmm2", false},
        {64, "62 F2 74 28 52 C2", "vdpphps ymm0, ymm1, ymm2", false},
        {64, "62 F2 74 58 52 00",
         "vdpphps zmm0, zmm1, dword [rax]{1to16}", false},
        {64, "C4 E3 71 42 C2 01", "vmpsadbw xmm0, xmm1, xmm2, 0x1", false},
        {64, "C4 E3 75 42 C2 01", "vmpsadbw ymm0, ymm1, ymm2, 0x1", false},
        {64, "62 F3 76 48 42 C2 01",
         "vmpsadbw zmm0, zmm1, zmm2, 0x1", false},
        {64, "62 F3 76 29 42 C2 01",
         "vmpsadbw ymm0{k1}, ymm1, ymm2, 0x1", false},
    /* TC-197 / ADR-0140：AVX-512 FP16 遗留非转换（10 助记符代表） */
        {64, "62 F5 7C 08 2F C1", "vcomish xmm0, xmm1", false},
        {64, "62 F5 7C 18 2F C1", "vcomish xmm0{sae}, xmm1", false},
        {64, "62 F5 7C 08 2E C1", "vucomish xmm0, xmm1", false},
        {64, "62 F3 7C 48 56 C1 01", "vreduceph zmm0, zmm1, 0x1", false},
        {64, "62 F3 7C 58 56 00 01",
         "vreduceph zmm0, word [rax]{1to32}, 0x1", false},
        {64, "62 F3 7C C9 56 C1 01",
         "vreduceph zmm0{k1}{z}, zmm1, 0x1", false},
        {64, "62 F3 7C 08 57 C1 01",
         "vreducesh xmm0, xmm0, xmm1, 0x1", false},
        {64, "62 F3 7C 48 08 C1 01",
         "vrndscaleph zmm0, zmm1, 0x1", false},
        {64, "62 F3 7C 08 0A C1 01",
         "vrndscalesh xmm0, xmm0, xmm1, 0x1", false},
        {64, "62 F6 77 08 D7 C2", "vfcmulcsh xmm0, xmm1, xmm2", false},
        {64, "62 F6 76 08 D7 00",
         "vfmulcsh xmm0, xmm1, dword [rax]", false},
        {64, "62 F6 77 48 D6 C2", "vfcmulcph zmm0, zmm1, zmm2", false},
        {64, "62 F6 76 58 D6 00",
         "vfmulcph zmm0, zmm1, dword [rax]{1to16}", false},
        {64, "62 F6 76 C9 D6 C2",
         "vfmulcph zmm0{k1}{z}, zmm1, zmm2", false},
    /* TC-203 / ADR-0146：AVX-512 FP16 遗留非转换第二批（11 助记符代表） */
        {64, "62 F6 7D 48 42 C1", "vgetexpph zmm0, zmm1", false},
        {64, "62 F6 7D 18 42 C1", "vgetexpph zmm0{sae}, zmm1", false},
        {64, "62 F6 7D 58 42 00",
         "vgetexpph zmm0, word [rax]{1to32}", false},
        {64, "62 F6 75 08 43 C2", "vgetexpsh xmm0, xmm1, xmm2", false},
        {64, "62 F6 75 18 43 C2",
         "vgetexpsh xmm0{sae}, xmm1, xmm2", false},
    /* TC-255 / ADR-0192：vgetexpss/sd 三操作数 NDS；旧两操作数字节重解。 */
        {64, "62 F2 75 08 43 C2", "vgetexpss xmm0, xmm1, xmm2", false},
        {64, "62 F2 75 08 43 00",
         "vgetexpss xmm0, xmm1, dword [rax]", false},
        {64, "62 F2 DD 08 43 DD", "vgetexpsd xmm3, xmm4, xmm5", false},
        {64, "62 F2 DD 08 43 18",
         "vgetexpsd xmm3, xmm4, qword [rax]", false},
        {64, "62 F2 7D 08 43 C1", "vgetexpss xmm0, xmm0, xmm1", false},
    /* TC-256 / ADR-0193：标量 reduce/rndscale 三操作数 NDS；末两条是
     * 旧三操作数字节（vvvv=0），按 NDS 重解为 xmm0 源。 */
        {64, "62 F3 75 08 57 C2 03",
         "vreducess xmm0, xmm1, xmm2, 0x3", false},
        {64, "62 F3 75 08 57 00 03",
         "vreducess xmm0, xmm1, dword [rax], 0x3", false},
        {64, "62 F3 DD 08 57 DD 02",
         "vreducesd xmm3, xmm4, xmm5, 0x2", false},
        {64, "62 F3 75 08 0A C2 01",
         "vrndscaless xmm0, xmm1, xmm2, 0x1", false},
        {64, "62 F3 DD 08 0B DD 04",
         "vrndscalesd xmm3, xmm4, xmm5, 0x4", false},
        {64, "62 F3 7D 08 57 C1 03",
         "vreducess xmm0, xmm0, xmm1, 0x3", false},
        {64, "62 F3 7D 08 0A C1 01",
         "vrndscaless xmm0, xmm0, xmm1, 0x1", false},
    /* TC-257 / ADR-0194：VPCLMULQDQ 的 EVEX 128/256/512 位。128/256 位在
     * ADR-0195 起写 `{evex}`，参与往返；512 位本来只能编 EVEX。 */
        {64, "62 F3 75 08 44 C2 03",
         "{evex} vpclmulqdq xmm0, xmm1, xmm2, 0x3", false},
        {64, "62 F3 75 28 44 C2 03",
         "{evex} vpclmulqdq ymm0, ymm1, ymm2, 0x3", false},
        {64, "62 F3 75 08 44 00 03",
         "{evex} vpclmulqdq xmm0, xmm1, [rax], 0x3", false},
        {64, "62 F3 75 48 44 C2 03",
         "vpclmulqdq zmm0, zmm1, zmm2, 0x3", false},
    /* ADR-0195：EVEX 128/256 位与「排在前面」的 VEX 行签名兼容时必须写
     * `{evex}`，否则重编首匹配 VEX、字节改变。往返由 check_one 验证。 */
        {64, "62 F1 6C 08 58 08",
         "{evex} vaddps xmm1, xmm2, [rax]", false},
        {64, "62 F1 6C 28 59 CB",
         "{evex} vmulps ymm1, ymm2, ymm3", false},
        {64, "62 F1 6E 08 58 CB",
         "{evex} vaddss xmm1, xmm2, xmm3", false},
        {64, "62 F1 7C 08 11 08",
         "{evex} vmovups [rax], xmm1", false},
    /* 反向：EVEX 行在前（vpdpbssd）或形状只有 EVEX 能编（k 目标）时，
     * 默认重编已经落 EVEX，不写装饰符。 */
        {64, "62 F2 77 08 50 C2", "vpdpbssd xmm0, xmm1, xmm2", false},
        {64, "62 F1 74 08 C2 C2 00",
         "vcmpps k0, xmm1, xmm2, 0x0", false},
        {64, "62 F6 75 48 2C C2", "vscalefph zmm0, zmm1, zmm2", false},
        {64, "62 F6 75 18 2C C2",
         "vscalefph zmm0{rn-sae}, zmm1, zmm2", false},
        {64, "62 F6 75 08 2D C2", "vscalefsh xmm0, xmm1, xmm2", false},
        {64, "62 F6 7D 48 4C C1", "vrcpph zmm0, zmm1", false},
        {64, "62 F6 7D 08 4D C1", "vrcpsh xmm0, xmm1", false},
        {64, "62 F6 7D 48 4E C1", "vrsqrtph zmm0, zmm1", false},
        {64, "62 F6 7D 08 4F C1", "vrsqrtsh xmm0, xmm1", false},
        {64, "62 F3 7C 48 66 C8 01", "vfpclassph k1, zmm0, 0x1", false},
        {64, "62 F3 7C 58 66 08 01",
         "vfpclassph k1, word [rax]{1to32}, 0x1", false},
        {64, "62 F3 7C 08 67 C8 01", "vfpclasssh k1, xmm0, 0x1", false},
        {64, "62 F5 76 08 10 C2", "vmovsh xmm0, xmm1, xmm2", false},
        {64, "62 F5 6E 89 10 CB",
         "vmovsh xmm1{k1}{z}, xmm2, xmm3", false},
        {64, "62 F5 7E 08 10 00", "vmovsh xmm0, word [rax]", false},
        {64, "62 F5 7E 08 11 00", "vmovsh word [rax], xmm0", false},
        {64, "62 F5 7E 09 11 08",
         "vmovsh word [rax]{k1}, xmm1", false},
    /* TC-204 / ADR-0147：AVX-512 FP16 收尾补码（getmant / compare） */
        {64, "62 F3 7C 48 26 E5 05",
         "vgetmantph zmm4, zmm5, 0x5", false},
        {64, "62 F3 7C 18 26 C1 05",
         "vgetmantph zmm0{sae}, zmm1, 0x5", false},
        {64, "62 F3 74 18 27 C2 00",
         "vgetmantsh xmm0{sae}, xmm1, xmm2, 0x0", false},
        {64, "62 F3 5C 48 C2 DD 02",
         "vcmpph k3, zmm4, zmm5, 0x2", false},
        {64, "62 F3 5C 18 C2 DD 02",
         "vcmpph k3{sae}, zmm4, zmm5, 0x2", false},
        {64, "62 F3 6E 18 C2 CB 05",
         "vcmpsh k1{sae}, xmm2, xmm3, 0x5", false},
    /* TC-205 / ADR-0148：AVX10.2 饱和转换 + AVX-512F 无符号转换 */
        {64, "62 F5 FC 08 6D C1", "vcvttpd2dqs xmm0, xmm1", false},
        {64, "62 F5 FC 28 6D C1", "vcvttpd2dqs xmm0, ymm1", false},
        {64, "62 F5 FC 48 6D C1", "vcvttpd2dqs ymm0, zmm1", false},
        {64, "62 F5 FC 18 6D C1", "vcvttpd2dqs ymm0{sae}, zmm1", false},
        {64, "62 F5 FC 18 6D 00",
         "vcvttpd2dqs xmm0, qword [rax]{1to2}", false},
        {64, "62 F5 FC 58 6D 00",
         "vcvttpd2dqs ymm0, qword [rax]{1to8}", false},
        {64, "62 F5 FC CB 6D CA", "vcvttpd2dqs ymm1{k3}{z}, zmm2", false},
        {64, "62 F5 FD 48 6D C1", "vcvttpd2qqs zmm0, zmm1", false},
        {64, "62 F5 FC 48 6C C1", "vcvttpd2udqs ymm0, zmm1", false},
        {64, "62 F5 FD 58 6C 00",
         "vcvttpd2uqqs zmm0, qword [rax]{1to8}", false},
        {64, "62 F5 7C 08 6D C1", "vcvttps2dqs xmm0, xmm1", false},
        {64, "62 F5 7C 58 6D 00",
         "vcvttps2dqs zmm0, dword [rax]{1to16}", false},
        {64, "62 F5 7D 48 6D C1", "vcvttps2qqs zmm0, ymm1", false},
        {64, "62 F5 7D 58 6C 00",
         "vcvttps2uqqs zmm0, dword [rax]{1to8}", false},
        {64, "62 F5 7F 08 6D C1", "vcvttsd2sis eax, xmm1", false},
        {64, "62 F5 FF 18 6D C1", "vcvttsd2sis rax{sae}, xmm1", false},
        {64, "62 F5 7F 08 6C C1", "vcvttsd2usis eax, xmm1", false},
        {64, "62 F5 7E 08 6D C1", "vcvttss2sis eax, xmm1", false},
        {64, "62 F5 FE 08 6C 00",
         "vcvttss2usis rax, dword [rax]", false},
        {64, "62 F1 7C 08 79 C1", "vcvtps2udq xmm0, xmm1", false},
        {64, "62 F1 7C 18 79 C1", "vcvtps2udq zmm0{rn-sae}, zmm1", false},
        {64, "62 F1 7C 18 78 C1", "vcvttps2udq zmm0{sae}, zmm1", false},
        {64, "62 F1 7C 08 78 C1", "vcvttps2udq xmm0, xmm1", false},
    /* TC-206 / ADR-0149：HINT_NOP 前半段的宽度、opcode 组与 prefetch 行序裁决 */
        {64, "66 0F 18 C8", "hint_nop1 ax", false},
        {64, "0F 18 C8", "hint_nop1 eax", false},
        {64, "48 0F 18 C8", "hint_nop1 rax", false},
        {64, "66 0F 18 08", "hint_nop1 word [rax]", false},
        {64, "0F 18 08", "prefetcht0 [rax]", false},
        {64, "66 41 0F 18 C8", "hint_nop1 r8w", false},
        {64, "0F 18 20", "prefetchrst2 [rax]", false},
        {64, "66 0F 18 20", "hint_nop4 word [rax]", false},
        {64, "0F 18 28", "hint_nop5 dword [rax]", false},
        {64, "66 0F 19 00", "hint_nop8 word [rax]", false},
        {64, "0F 19 F8", "hint_nop15 eax", false},
        {64, "48 0F 1A C0", "hint_nop16 rax", false},
        {64, "66 0F 1A E0", "hint_nop20 ax", false},
        {64, "0F 1A E0", "hint_nop20 eax", false},
    /* TC-209 / ADR-0152：HINT_NOP 收尾的宽度、opcode 组与 prefetch/nop 裁决 */
        {64, "66 0F 18 C0", "hint_nop0 ax", false},
        {64, "0F 18 C0", "hint_nop0 eax", false},
        {64, "48 0F 18 C0", "hint_nop0 rax", false},
        {64, "66 0F 18 00", "hint_nop0 word [rax]", false},
        {64, "0F 18 00", "prefetchnta [rax]", false},
        {64, "66 0F 1D E0", "hint_nop44 ax", false},
        {64, "48 0F 1D E0", "hint_nop44 rax", false},
        {64, "66 0F 1D 20", "hint_nop44 word [rax]", false},
        {64, "66 0F 1E C0", "hint_nop48 ax", false},
        {64, "0F 1E C0", "hint_nop48 eax", false},
        {64, "66 0F 1E F8", "hint_nop55 ax", false},
        {64, "66 0F 1F C0", "hint_nop56 ax", false},
        {64, "0F 1F C0", "hint_nop56 eax", false},
        {64, "0F 1F 00", "hint_nop56 dword [rax]", false},
        {64, "66 0F 1F F8", "hint_nop63 ax", false},
        {64, "48 0F 1F F8", "hint_nop63 rax", false},
        {64, "66 0F 1F 38", "hint_nop63 word [rax]", false},
    /* TC-210 / ADR-0153：XOP（TBM/LWP）与 0x8F 的 pop 判别 */
        {64, "8F E9 78 01 CB", "blcfill eax, ebx", false},
        {64, "8F E9 F8 01 CB", "blcfill rax, rbx", false},
        {64, "8F E9 78 01 08", "blcfill eax, dword [rax]", false},
        {64, "8F E9 F8 01 08", "blcfill rax, qword [rax]", false},
        {64, "8F E9 78 02 F3", "blci eax, ebx", false},
        {64, "8F E9 78 01 EB", "blcic eax, ebx", false},
        {64, "8F E9 78 02 CB", "blcmsk eax, ebx", false},
        {64, "8F E9 78 01 DB", "blcs eax, ebx", false},
        {64, "8F E9 78 01 D3", "blsfill eax, ebx", false},
        {64, "8F E9 78 01 F3", "blsic eax, ebx", false},
        {64, "8F E9 78 01 FB", "t1mskc eax, ebx", false},
        {64, "8F E9 78 01 E3", "tzmsk eax, ebx", false},
        {64, "8F C9 78 01 C8", "blcfill eax, r8d", false},
        {64, "8F E9 38 01 C8", "blcfill r8d, eax", false},
        {64, "8F E9 78 12 C0", "llwpcb eax", false},
        {64, "8F E9 F8 12 C0", "llwpcb rax", false},
        {64, "8F C9 78 12 C0", "llwpcb r8d", false},
        {64, "8F E9 78 12 C8", "slwpcb eax", false},
        {64, "8F E9 F8 12 C8", "slwpcb rax", false},
        {64, "8F C9 78 12 C8", "slwpcb r8d", false},
        {32, "8F E9 78 01 CB", "blcfill eax, ebx", false},
        {16, "8F E9 78 01 CB", "blcfill eax, ebx", false},
        /* 0x8F 的 pop 路径不受 XOP 判别影响 */
        {64, "8F 00", "pop qword [rax]", false},
        {64, "66 8F 00", "pop word [rax]", false},
    /* TC-212 / ADR-0154：XOP 向量族（map 8/9/10，rmv/rvm/imm8） */
        {64, "8F E9 78 80 C1", "vfrczps xmm0, xmm1", false},
        {64, "8F E9 7C 80 C1", "vfrczps ymm0, ymm1", false},
        {64, "8F E9 78 80 00", "vfrczps xmm0, [rax]", false},
        {64, "8F E9 7C 81 00", "vfrczpd ymm0, [rax]", false},
        {64, "8F E9 78 82 00", "vfrczss xmm0, dword [rax]", false},
        {64, "8F E9 78 83 00", "vfrczsd xmm0, qword [rax]", false},
        {64, "8F E9 78 C1 C1", "vphaddbw xmm0, xmm1", false},
        {64, "8F E9 78 CB C1", "vphadddq xmm0, xmm1", false},
        {64, "8F E9 78 DB C1", "vphaddudq xmm0, xmm1", false},
        {64, "8F E9 78 E3 C1", "vphsubdq xmm0, xmm1", false},
        {64, "8F E9 68 90 C1", "vprotb xmm0, xmm1, xmm2", false},
        {64, "8F E9 F0 90 00", "vprotb xmm0, xmm1, [rax]", false},
        {64, "8F E9 70 90 00", "vprotb xmm0, [rax], xmm1", false},
        {64, "8F E8 78 C0 C1 05", "vprotb xmm0, xmm1, 0x5", false},
        {64, "8F E9 68 98 C1", "vpshab xmm0, xmm1, xmm2", false},
        {64, "8F E9 F0 98 00", "vpshab xmm0, xmm1, [rax]", false},
        {64, "8F E9 70 98 00", "vpshab xmm0, [rax], xmm1", false},
        {64, "8F E9 68 94 C1", "vpshlb xmm0, xmm1, xmm2", false},
    /* TC-213 / ADR-0155：XOP 比较族（map 8 CC-CF / EC-EF，NDS + imm8） */
        {64, "8F E8 70 CC C2 03", "vpcomb xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 CD C2 03", "vpcomw xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 CE C2 03", "vpcomd xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 CF C2 03", "vpcomq xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 EC C2 03", "vpcomub xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 ED C2 03", "vpcomuw xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 EE C2 03", "vpcomud xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 EF C2 03", "vpcomuq xmm0, xmm1, xmm2, 0x3", false},
        {64, "8F E8 70 CC 00 03", "vpcomb xmm0, xmm1, [rax], 0x3", false},
        /* 省略第二源的字节：反汇编按完整四操作数文本还原 */
        {64, "8F E8 78 CC C2 03", "vpcomb xmm0, xmm0, xmm2, 0x3", false},
    /* TC-214 / ADR-0156：XOP /is4 四操作数族（imm8 高 4 位为寄存器） */
        {64, "8F E8 70 A2 C2 30", "vpcmov xmm0, xmm1, xmm2, xmm3", false},
        {64, "8F E8 70 A2 00 30", "vpcmov xmm0, xmm1, [rax], xmm3", false},
        {64, "8F E8 F0 A2 00 20", "vpcmov xmm0, xmm1, xmm2, [rax]", false},
        {64, "8F E8 74 A2 C2 30", "vpcmov ymm0, ymm1, ymm2, ymm3", false},
        {64, "8F E8 74 A2 00 30", "vpcmov ymm0, ymm1, [rax], ymm3", false},
        {64, "8F E8 F0 A3 C3 20", "vpperm xmm0, xmm1, xmm2, xmm3", false},
        {64, "8F E8 F0 A3 00 20", "vpperm xmm0, xmm1, xmm2, [rax]", false},
        {64, "8F E8 70 A3 00 30", "vpperm xmm0, xmm1, [rax], xmm3", false},
        {64, "8F E8 70 85 C2 30", "vpmacssww xmm0, xmm1, xmm2, xmm3", false},
        {64, "8F E8 70 8F C2 30", "vpmacssdqh xmm0, xmm1, xmm2, xmm3", false},
        {64, "8F E8 70 B6 C2 30", "vpmadcswd xmm0, xmm1, xmm2, xmm3", false},
    /* TC-215 / ADR-0157：TBM bextr（XOP M10，尾随 imm32） */
        {64, "8F EA 78 10 C3 78 56 34 12", "bextr eax, ebx, 0x12345678", false},
        {64, "8F EA F8 10 C3 78 56 34 12", "bextr rax, rbx, 0x12345678", false},
        {64, "8F EA 78 10 03 78 56 34 12",
         "bextr eax, dword [rbx], 0x12345678", false},
        {64, "8F EA F8 10 03 78 56 34 12",
         "bextr rax, qword [rbx], 0x12345678", false},
        {64, "8F 4A F8 10 C1 78 56 34 12", "bextr r8, r9, 0x12345678", false},
        {32, "8F EA 78 10 C3 78 56 34 12", "bextr eax, ebx, 0x12345678", false},
        {16, "8F EA 78 10 C3 78 56 34 12", "bextr eax, ebx, 0x12345678", false},
    /* TC-216 / ADR-0158：Intel Key Locker（F3 0F 38 传统 SSE） */
        {64, "F3 0F 38 FA C3", "encodekey128 eax, ebx", false},
        {64, "F3 45 0F 38 FA C1", "encodekey128 r8d, r9d", false},
        {64, "F3 0F 38 FB C3", "encodekey256 eax, ebx", false},
        {64, "F3 0F 38 DC CA", "loadiwkey xmm1, xmm2", false},
        {64, "F3 45 0F 38 DC C1", "loadiwkey xmm8, xmm9", false},
        {64, "F3 0F 38 DC 00", "aesenc128kl xmm0, [rax]", false},
        {64, "F3 44 0F 38 DC 00", "aesenc128kl xmm8, [rax]", false},
        {64, "F3 41 0F 38 DC 40 10", "aesenc128kl xmm0, [r8+0x10]", false},
        {64, "F3 0F 38 DD 00", "aesdec128kl xmm0, [rax]", false},
        {64, "F3 0F 38 DE 00", "aesenc256kl xmm0, [rax]", false},
        {64, "F3 0F 38 DF 00", "aesdec256kl xmm0, [rax]", false},
        {64, "F3 0F 38 D8 00", "aesencwide128kl [rax]", false},
        {64, "F3 0F 38 D8 08", "aesdecwide128kl [rax]", false},
        {64, "F3 0F 38 D8 10", "aesencwide256kl [rax]", false},
        {64, "F3 0F 38 D8 18", "aesdecwide256kl [rax]", false},
        {32, "F3 0F 38 D8 00", "aesencwide128kl [eax]", false},
        {16, "F3 0F 38 FA C3", "encodekey128 eax, ebx", false},
    /* TC-217 / ADR-0159：Intel AMX（tmm 寄存器、强制 SIB、VEX MAP5） */
        /* 49 一个 opcode 的四种身份（pp + /n + R0 组合） */
        {64, "C4 E2 78 49 00", "ldtilecfg [rax]", false},
        {64, "C4 E2 79 49 00", "sttilecfg [rax]", false},
        {64, "C4 E2 78 49 C0", "tilerelease", false},
        {64, "C4 E2 7B 49 C0", "tilezero tmm0", false},
        {64, "C4 E2 7B 49 F8", "tilezero tmm7", false},
        /* 4B 一码三义：F2=tileloadd、66=tileloaddt1、F3=tilestored（/s） */
        {64, "C4 E2 7B 4B 04 18", "tileloadd tmm0, [rax+rbx]", false},
        {64, "C4 E2 7B 4B 04 20", "tileloadd tmm0, [rax]", false},
        {64, "C4 E2 7B 4B 04 58", "tileloadd tmm0, [rax+rbx*2]", false},
        {64, "C4 E2 7B 4B 44 20 10", "tileloadd tmm0, [rax+0x10]", false},
        {64, "C4 82 7B 4B 3C 08", "tileloadd tmm7, [r8+r9]", false},
        {64, "C4 E2 79 4B 0C 11", "tileloaddt1 tmm1, [rcx+rdx]", false},
        {64, "C4 E2 7A 4B 14 3E", "tilestored [rsi+rdi], tmm2", false},
        /* AMX-INT8 / BF16 / FP16：3 操作数 NDS3（reg=op0、rm=op1、vvvv=op2） */
        {64, "C4 E2 6B 5E C1", "tdpbssd tmm0, tmm1, tmm2", false},
        {64, "C4 E2 52 5E DC", "tdpbsud tmm3, tmm4, tmm5", false},
        {64, "C4 E2 79 5E F7", "tdpbusd tmm6, tmm7, tmm0", false},
        {64, "C4 E2 60 5E CA", "tdpbuud tmm1, tmm2, tmm3", false},
        {64, "C4 E2 6A 5C C1", "tdpbf16ps tmm0, tmm1, tmm2", false},
        {64, "C4 E2 53 5C DC", "tdpfp16ps tmm3, tmm4, tmm5", false},
        /* AMX-FP8：VEX MAP5（第二字节 E5） */
        {64, "C4 E5 68 FD C1", "tdpbf8ps tmm0, tmm1, tmm2", false},
        {64, "C4 E5 69 FD C1", "tdphf8ps tmm0, tmm1, tmm2", false},
        {64, "C4 E5 6B FD C1", "tdpbhf8ps tmm0, tmm1, tmm2", false},
        {64, "C4 E5 6A FD C1", "tdphbf8ps tmm0, tmm1, tmm2", false},
        /* AMX-TRANSPOSE / AMX-MOVRS */
        {64, "C4 E2 7A 5F C1", "ttransposed tmm0, tmm1", false},
        {64, "C4 E2 6A 6C C1", "ttdpbf16ps tmm0, tmm1, tmm2", false},
        {64, "C4 E2 78 6E 04 18", "t2rpntlvwz0 tmm0, [rax+rbx]", false},
        {64, "C4 E2 78 6F 04 18", "t2rpntlvwz0t1 tmm0, [rax+rbx]", false},
        {64, "C4 E2 79 6E 04 18", "t2rpntlvwz1 tmm0, [rax+rbx]", false},
        {64, "C4 E2 79 6F 04 18", "t2rpntlvwz1t1 tmm0, [rax+rbx]", false},
        {64, "C4 E2 7B 4A 04 18", "tileloaddrs tmm0, [rax+rbx]", false},
        {64, "C4 E2 79 4A 04 18", "tileloaddrst1 tmm0, [rax+rbx]", false},
    /* TC-218 / ADR-0160：Intel AMX-COMPLEX 与 AMX-TF32 */
        /* 6C 一码三义：F3=ttdpbf16ps、66=tcmmimfp16ps、NP=tcmmrlfp16ps */
        {64, "C4 E2 69 6C C1", "tcmmimfp16ps tmm0, tmm1, tmm2", false},
        {64, "C4 E2 68 6C C1", "tcmmrlfp16ps tmm0, tmm1, tmm2", false},
        {64, "C4 E2 69 48 C1", "tmmultf32ps tmm0, tmm1, tmm2", false},
    /* TC-219 / ADR-0161：Intel AMX-AVX512 */
        {64, "62 F2 7E 48 4A C1", "tcvtrowd2ps zmm0, tmm1, eax", false},
        {64, "62 F3 7E 48 07 C1 03", "tcvtrowd2ps zmm0, tmm1, 0x3", false},
        {64, "62 F2 7F 48 6D C1", "tcvtrowps2bf16h zmm0, tmm1, eax", false},
        {64, "62 F3 7F 48 07 C1 03", "tcvtrowps2bf16h zmm0, tmm1, 0x3", false},
        {64, "62 F2 7E 48 6D C1", "tcvtrowps2bf16l zmm0, tmm1, eax", false},
        {64, "62 F3 7E 48 77 C1 03", "tcvtrowps2bf16l zmm0, tmm1, 0x3", false},
        {64, "62 F2 7C 48 6D C1", "tcvtrowps2phh zmm0, tmm1, eax", false},
        {64, "62 F3 7C 48 07 C1 03", "tcvtrowps2phh zmm0, tmm1, 0x3", false},
        {64, "62 F2 7D 48 6D C1", "tcvtrowps2phl zmm0, tmm1, eax", false},
        {64, "62 F3 7F 48 77 C1 03", "tcvtrowps2phl zmm0, tmm1, 0x3", false},
        {64, "62 F2 7D 48 4A C1", "tilemovrow zmm0, tmm1, eax", false},
        {64, "62 F3 7D 48 07 C1 03", "tilemovrow zmm0, tmm1, 0x3", false},
    /* TC-198 / ADR-0141：HINT_NOP 族的宽度与 opcode 组边界 */
        {64, "66 0F 1A E8", "hint_nop21 ax", false},
        {64, "0F 1A E8", "hint_nop21 eax", false},
        {64, "48 0F 1A E8", "hint_nop21 rax", false},
        {64, "66 0F 1A 28", "hint_nop21 word [rax]", false},
        {64, "0F 1A 28", "hint_nop21 dword [rax]", false},
        {64, "66 41 0F 1A E8", "hint_nop21 r8w", false},
        {64, "66 0F 1A F8", "hint_nop23 ax", false},
        {64, "0F 1B C0", "hint_nop24 eax", false},
        {64, "0F 1B F8", "hint_nop31 eax", false},
        {64, "66 0F 1C C0", "hint_nop32 ax", false},
        {64, "0F 1C F8", "hint_nop39 eax", false},
        {64, "0F 1D C0", "hint_nop40 eax", false},
        {64, "66 0F 1D D8", "hint_nop43 ax", false},
    /* TC-199 / ADR-0142：XSAVE64 四条 + MOVRS/PREFETCH 族 */
        {64, "48 0F AE 30", "xsaveopt64 [rax]", false},
        {64, "48 0F C7 20", "xsavec64 [rax]", false},
        {64, "48 0F C7 28", "xsaves64 [rax]", false},
        {64, "48 0F C7 18", "xrstors64 [rax]", false},
        {64, "0F 18 38", "prefetchit0 [rax]", false},
        {64, "0F 18 30", "prefetchit1 [rax]", false},
        {64, "0F 18 20", "prefetchrst2 [rax]", false},
        {64, "67 0F 38 8A 03", "movrs al, byte [ebx]", false},
        {64, "44 0F 38 8A 03", "movrs r8b, byte [rbx]", false},
        {64, "67 66 0F 38 8B 03", "movrs ax, word [ebx]", false},
        {64, "67 0F 38 8B 03", "movrs eax, dword [ebx]", false},
        {64, "48 0F 38 8B 03", "movrs rax, qword [rbx]", false},
    /* TC-201 / ADR-0144：AVX-VNNI VEX 族（16 助记符，xmm/ymm 交替）。
     * 单条 DecCase 只验解码：默认方言重编会按 INV-04 选 EVEX；整段往返
     * 用 cpu avxvnni* 覆盖同一批 VEX 字节。 */
        {64, "C4 E2 71 50 C2", "vpdpbusd xmm0, xmm1, xmm2", true},
        {64, "C4 E2 75 51 C2", "vpdpbusds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 71 52 C2", "vpdpwssd xmm0, xmm1, xmm2", true},
        {64, "C4 E2 75 53 C2", "vpdpwssds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 73 50 C2", "vpdpbssd xmm0, xmm1, xmm2", true},
        {64, "C4 E2 77 51 C2", "vpdpbssds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 72 50 C2", "vpdpbsud xmm0, xmm1, xmm2", true},
        {64, "C4 E2 76 51 C2", "vpdpbsuds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 70 50 C2", "vpdpbuud xmm0, xmm1, xmm2", true},
        {64, "C4 E2 74 51 C2", "vpdpbuuds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 72 D2 C2", "vpdpwsud xmm0, xmm1, xmm2", true},
        {64, "C4 E2 76 D3 C2", "vpdpwsuds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 71 D2 C2", "vpdpwusd xmm0, xmm1, xmm2", true},
        {64, "C4 E2 75 D3 C2", "vpdpwusds ymm0, ymm1, ymm2", true},
        {64, "C4 E2 70 D2 C2", "vpdpwuud xmm0, xmm1, xmm2", true},
        {64, "C4 E2 74 D3 C2", "vpdpwuuds ymm0, ymm1, ymm2", true},
    /* TC-202 / ADR-0145：零扩展部分向量拷贝四形态，均可按源码往返。 */
        {64, "62 F1 7E 08 7E C1", "vmovd xmm0, xmm1", false},
        {64, "62 F5 7E 08 6E C1", "vmovw xmm0, xmm1", false},
        {64, "62 F5 7D 08 6E C0", "vmovw xmm0, ax", false},
        {64, "62 F5 7D 08 7E C0", "vmovw ax, xmm0", false},
    /* TC-207 / ADR-0150：掩码 VMOVW 只落在加载方向；无 aaa 仍走 NM 行。 */
        {64, "62 F5 7D 89 6E 08", "vmovw xmm1{k1}{z}, word [rax]", false},
        {64, "62 F5 7D 09 6E 08", "vmovw xmm1{k1}, word [rax]", false},
        {64, "62 F5 7D 89 6E C0", "vmovw xmm0{k1}{z}, ax", false},
        {64, "62 D5 7D 8B 6E C1", "vmovw xmm0{k3}{z}, r9w", false},
    /* TC-229 / ADR-0169：未来 ISA 三条，均可按源码往返。 */
        {64, "F2 0F 38 F8 D8", "urdmsr rax, rbx", false},
        {64, "F3 0F 38 F8 C3", "uwrmsr rax, rbx", false},
        {64, "62 F6 7C 08 81 C1", "vbitrev xmm0, xmm1", false},
        {64, "62 F6 7C 48 81 C1", "vbitrev zmm0, zmm1", false},
    /* TC-230 / ADR-0170：APX EVEX map4 四条，NDD + 固定组。 */
        {64, "62 F4 7C 18 FF F3", "push2 rax, rbx", false},
        {64, "62 F4 64 18 FF F0", "push2 rbx, rax", false},
        {64, "62 F4 FC 18 FF F3", "push2p rax, rbx", false},
        {64, "62 F4 7C 18 8F C3", "pop2 rax, rbx", false},
        {64, "62 F4 FC 18 8F C3", "pop2p rax, rbx", false},
    /* TC-234 / BUG-049：APX 的 EVEX.aaa[1:0] 必须为 0（aaa[2] 是 NF，不是
     * 掩码）。aaa != 0 的字节不再认成 push2/pop2。这里只喂到操作码——没有
     * 形式命中时回退只吃「前缀 + 操作码」，ModRM 的长度要靠形式才定得下来。 */
        {64, "62 F4 7C 1D FF", "db 0x62, 0xF4, 0x7C, 0x1D, 0xFF", true},
        {64, "62 F4 7C 1C FF", "db 0x62, 0xF4, 0x7C, 0x1C, 0xFF", true},
        {64, "62 F4 7C 1B 8F", "db 0x62, 0xF4, 0x7C, 0x1B, 0x8F", true},
    /* TC-235 / ADR-0174：APX 的 NF 走 EVEX.aaa 的 bit2。NF 形式渲染成
     * `{nf}` 前缀（它隐含选 EVEX，不再重复写 `{evex}`）；ND=0 且 NF=0 的
     * APX 两操作数形式必须写 `{evex}`，否则重编会落回传统 `48 01 d8`。 */
        {64, "62 F4 FC 08 03 C3", "{evex} add rax, rbx", false},
        {64, "62 F4 FC 0C 03 C3", "{nf} add rax, rbx", false},
        {64, "62 F4 7C 08 03 C3", "{evex} add eax, ebx", false},
        {64, "62 F4 7D 08 03 C3", "{evex} add ax, bx", false},
        {64, "62 F4 7C 08 02 C3", "{evex} add al, bl", false},
        {64, "62 F4 FC 08 03 03", "{evex} add rax, qword [rbx]", false},
        {64, "62 F4 FC 08 01 03", "{evex} add qword [rbx], rax", false},
        /* 低两位非零仍是非法掩码（NF 只吃 bit2）；只有到操作码为止的
         * 五字节退 db，理由同 TC-234。 */
        {64, "62 F4 FC 09 03", "db 0x62, 0xF4, 0xFC, 0x09, 0x03", true},
    /* TC-236 / ADR-0175：APX 三操作数 ND（b=1 = ND，不是广播）。位置由
     * 操作数个数自证：`vvvv = op0`，NDD3 的 reg/rm 是 op1/op2，NDM 相反。
     * ND 形式不渲染 `{evex}`（b 位已经写明），`{nf}` 仍按 aaa bit2 渲染。 */
        {64, "62 F4 FC 18 03 D9", "add rax, rbx, rcx", false},
        {64, "62 F4 FC 1C 03 D9", "{nf} add rax, rbx, rcx", false},
        {64, "62 F4 7C 18 03 D9", "add eax, ebx, ecx", false},
        {64, "62 F4 7D 18 03 D9", "add ax, bx, cx", false},
        {64, "62 F4 7C 18 02 D9", "add al, bl, cl", false},
        {64, "62 F4 7C 1C 02 D9", "{nf} add al, bl, cl", false},
        {64, "62 F4 FC 18 03 19", "add rax, rbx, qword [rcx]", false},
        {64, "62 F4 FC 18 03 59 08", "add rax, rbx, qword [rcx+0x8]", false},
        {64, "62 F4 FC 18 01 0B", "add rax, qword [rbx], rcx", false},
        {64, "62 F4 FC 1C 01 0B", "{nf} add rax, qword [rbx], rcx", false},
        {64, "62 F4 7C 18 00 0B", "add al, byte [rbx], cl", false},
        /* b=0 的两操作数形态不能被三操作数行抢走（`03 D9` 与三操作数同
         * 操作码，只差 b 位）；aaa 低两位非零仍非法（NF 只吃 bit2）。 */
        {64, "62 F4 FC 08 03 D9", "{evex} add rbx, rcx", false},
        {64, "62 F4 FC 19 03", "db 0x62, 0xF4, 0xFC, 0x19, 0x03", true},
    /* TC-237 / ADR-0176：APX add 立即数形状。两操作数 b=0 → `{evex}`；
     * 三操作数 b=1 → 不渲染 `{evex}`。尾随立即数按 `imm` 码取宽度：
     * ibs 1 字节，iz 在 16 位操作数上 2 字节、32/64 位 4 字节；`81`
     * 行里放得进 imm8 的值要带 `strict`，否则重编会择优成 `83`。 */
        {64, "62 F4 FC 08 83 C0 01", "{evex} add rax, 0x1", false},
        {64, "62 F4 FC 0C 83 C0 01", "{nf} add rax, 0x1", false},
        {64, "62 F4 7C 08 80 C0 01", "{evex} add al, 0x1", false},
        {64, "62 F4 7D 08 81 C0 FF 00", "{evex} add ax, 0xff", false},
        {64, "62 F4 FC 08 81 C0 7F 00 00 00",
         "{evex} add rax, strict dword 0x7f", false},
        {64, "62 F4 FC 08 83 00 01", "{evex} add qword [rax], 0x1", false},
        {64, "62 F4 FC 18 83 C3 01", "add rax, rbx, 0x1", false},
        {64, "62 F4 FC 1C 81 C3 34 12 00 00", "{nf} add rax, rbx, 0x1234",
         false},
        {64, "62 F4 7C 18 80 C3 12", "add al, bl, 0x12", false},
        {64, "62 F4 7D 18 81 C3 34 12", "add ax, bx, 0x1234", false},
        {64, "62 F4 7D 18 81 C3 7F 00", "add ax, bx, strict word 0x7f",
         false},
        {64, "62 F4 FC 18 83 03 01", "add rax, qword [rbx], 0x1", false},
    /* TC-231 / ADR-0171：REX2 两条，payload 08/09 + 50/58 基操作码。 */
        {64, "D5 08 50", "pushp rax", false},
        {64, "D5 08 53", "pushp rbx", false},
        {64, "D5 09 50", "pushp r8", false},
        {64, "D5 09 57", "pushp r15", false},
        {64, "D5 08 58", "popp rax", false},
        {64, "D5 09 5F", "popp r15", false},
    /* TC-232 / ADR-0172：EGPR R16–R31，EVEX map4 与 REX2 两路。 */
        {64, "62 FC 7C 10 FF F1", "push2 r16, r17", false},
        {64, "62 DC 04 10 FF F7", "push2 r31, r31", false},
        {64, "62 FC 7C 18 FF F0", "push2 rax, r16", false},
        {64, "62 F4 7C 10 FF F0", "push2 r16, rax", false},
        {64, "62 FC FC 10 FF F1", "push2p r16, r17", false},
        {64, "62 FC 7C 10 8F C1", "pop2 r16, r17", false},
        {64, "62 FC FC 10 8F C1", "pop2p r16, r17", false},
        {64, "D5 18 50", "pushp r16", false},
        {64, "D5 19 57", "pushp r31", false},
        {64, "D5 18 58", "popp r16", false},
        {64, "D5 19 5F", "popp r31", false},
    /* TC-233 / ADR-0173：movsx/movzx 的 r16 目的。66 必须改变目的宽度，
     * 否则解码结果重编会丢掉前缀（往返断裂）。 */
        {64, "66 0F BF C3", "movsx ax, bx", false},
        {64, "0F BF C3", "movsx eax, bx", false},
        {64, "66 0F B7 C3", "movzx ax, bx", false},
        {64, "66 0F BE C3", "movsx ax, bl", false},
        {64, "66 0F BF 03", "movsx ax, word [rbx]", false},
        {64, "66 0F B7 03", "movzx ax, word [rbx]", false},
        {64, "66 45 0F BF C1", "movsx r8w, r9w", false},
    /* TC-239 / ADR-0177：通用 REX2（map0）解成传统形式并带 `{rex2}`。
     * 有 EGPR 时也恒带装饰符，保证重编字节不变。 */
        {64, "D5 08 01 D8", "{rex2} add rax, rbx", false},
        {64, "D5 48 01 C0", "{rex2} add rax, r16", false},
        {64, "D5 18 01 C0", "{rex2} add r16, rax", false},
        {64, "D5 58 01 C8", "{rex2} add r16, r17", false},
        {64, "66 D5 00 01 D8", "{rex2} add ax, bx", false},
        {64, "D5 00 00 D8", "{rex2} add al, bl", false},
        {64, "D5 00 01 D8", "{rex2} add eax, ebx", false},
        {64, "D5 08 83 C0 01", "{rex2} add rax, 0x1", false},
        {64, "D5 08 01 18", "{rex2} add qword [rax], rbx", false},
        {64, "D5 08 03 03", "{rex2} add rax, qword [rbx]", false},
        {64, "D5 08 83 00 01", "{rex2} add qword [rax], 0x1", false},
        {64, "D5 08 05 34 12 00 00", "{rex2} add rax, 0x1234", false},
        {64, "D5 08 83 C1 7F", "{rex2} add rcx, 0x7f", false},
        {64, "D5 08 81 C1 80 00 00 00", "{rex2} add rcx, 0x80", false},
        {64, "D5 00 00 EC", "{rex2} add spl, bpl", false},
    /* TC-276 / ADR-0201：APX JMPABS 的 REX2 立即数（payload 0 + A1 + imm64）。 */
        {64, "D5 00 A1 89 67 45 23 01 00 00 00",
         "jmpabs 0x123456789", false},
    /* TC-240 / ADR-0178：arith 其余成员的 EVEX 解码（前四条带 `{nf}`）。 */
        {64, "62 F4 FC 08 0B C3", "{evex} or rax, rbx", false},
        {64, "62 F4 FC 08 23 C3", "{evex} and rax, rbx", false},
        {64, "62 F4 FC 08 2B C3", "{evex} sub rax, rbx", false},
        {64, "62 F4 FC 08 33 C3", "{evex} xor rax, rbx", false},
        {64, "62 F4 FC 08 13 C3", "{evex} adc rax, rbx", false},
        {64, "62 F4 FC 08 1B C3", "{evex} sbb rax, rbx", false},
        {64, "62 F4 FC 0C 0B C3", "{nf} or rax, rbx", false},
        {64, "62 F4 FC 0C 33 C3", "{nf} xor rax, rbx", false},
        {64, "62 F4 FC 18 0B D9", "or rax, rbx, rcx", false},
        {64, "62 F4 FC 18 13 D9", "adc rax, rbx, rcx", false},
        {64, "62 F4 FC 08 83 C8 01", "{evex} or rax, 0x1", false},
        {64, "62 F4 FC 08 83 D8 01", "{evex} sbb rax, 0x1", false},
        {64, "62 F4 FC 0C 83 C8 01", "{nf} or rax, 0x1", false},
    /* TC-240 / ADR-0178：7 条 arith 传统形式的 REX2 解码。 */
        {64, "D5 08 09 D8", "{rex2} or rax, rbx", false},
        {64, "D5 08 21 D8", "{rex2} and rax, rbx", false},
        {64, "D5 08 29 D8", "{rex2} sub rax, rbx", false},
        {64, "D5 08 31 D8", "{rex2} xor rax, rbx", false},
        {64, "D5 08 11 D8", "{rex2} adc rax, rbx", false},
        {64, "D5 08 19 D8", "{rex2} sbb rax, rbx", false},
        {64, "D5 08 39 D8", "{rex2} cmp rax, rbx", false},
        {64, "D5 48 09 C0", "{rex2} or rax, r16", false},
        {64, "D5 48 39 C0", "{rex2} cmp rax, r16", false},
        {64, "D5 08 09 18", "{rex2} or qword [rax], rbx", false},
        {64, "D5 08 0B 03", "{rex2} or rax, qword [rbx]", false},
        {64, "D5 08 83 C9 7F", "{rex2} or rcx, 0x7f", false},
        {64, "D5 08 81 C9 80 00 00 00", "{rex2} or rcx, 0x80", false},
        {64, "66 D5 00 09 D8", "{rex2} or ax, bx", false},
    /* TC-241 / ADR-0179：一元与移位的 EVEX 解码（not 不带 `{nf}`）。 */
        {64, "62 F4 FC 08 FF C0", "{evex} inc rax", false},
        {64, "62 F4 7C 08 FE C0", "{evex} inc al", false},
        {64, "62 F4 FC 0C FF C0", "{nf} inc rax", false},
        {64, "62 F4 7C 0C FE C0", "{nf} inc al", false},
        {64, "62 F4 FC 08 FF C8", "{evex} dec rax", false},
        {64, "62 F4 FC 08 F7 D8", "{evex} neg rax", false},
        {64, "62 F4 FC 0C F7 D8", "{nf} neg rax", false},
        {64, "62 F4 FC 08 F7 D0", "{evex} not rax", false},
        {64, "62 F4 7C 08 F6 D0", "{evex} not al", false},
        {64, "62 FC FC 08 FF C0", "{evex} inc r16", false},
        {64, "62 F4 FC 08 D1 E0", "{evex} shl rax, 1", false},
        {64, "62 F4 FC 0C D1 E0", "{nf} shl rax, 1", false},
        {64, "62 F4 FC 08 D3 E0", "{evex} shl rax, cl", false},
        {64, "62 F4 FC 0C D3 E0", "{nf} shl rax, cl", false},
        {64, "62 F4 FC 08 C1 E0 7F", "{evex} shl rax, 0x7f", false},
        {64, "62 F4 FC 0C C1 E0 7F", "{nf} shl rax, 0x7f", false},
        {64, "62 F4 FC 08 D1 20", "{evex} shl qword [rax], 1", false},
        {64, "62 F4 7C 08 D0 20", "{evex} shl byte [rax], 1", false},
        {64, "62 F4 7C 0C D2 E0", "{nf} shl al, cl", false},
        {64, "62 F4 7D 0C D3 E0", "{nf} shl ax, cl", false},
        {64, "62 F4 FC 08 D3 E8", "{evex} shr rax, cl", false},
        {64, "62 F4 FC 08 D3 F8", "{evex} sar rax, cl", false},
        {64, "62 F4 FC 08 D3 C0", "{evex} rol rax, cl", false},
        {64, "62 F4 FC 08 D3 C8", "{evex} ror rax, cl", false},
        {64, "62 F4 FC 08 D3 D0", "{evex} rcl rax, cl", false},
        {64, "62 F4 FC 08 D3 D8", "{evex} rcr rax, cl", false},
        {64, "62 FC FC 08 D1 E0", "{evex} shl r16, 1", false},
    /* TC-242 / ADR-0180：mov/jmp/call 的 REX2 解码（含 idz 的 W=0 与 /o
     * 操作码寄存器 bit4）。文本恒带 `{rex2}`，保证重编字节不变。 */
        {64, "D5 08 89 D8", "{rex2} mov rax, rbx", false},
        {64, "66 D5 00 89 D8", "{rex2} mov ax, bx", false},
        {64, "D5 00 88 D8", "{rex2} mov al, bl", false},
        {64, "D5 05 88 C8", "{rex2} mov r8b, r9b", false},
        {64, "66 D5 05 89 C8", "{rex2} mov r8w, r9w", false},
        {64, "D5 48 89 C0", "{rex2} mov rax, r16", false},
        {64, "D5 18 89 C0", "{rex2} mov r16, rax", false},
        {64, "D5 08 8B 03", "{rex2} mov rax, qword [rbx]", false},
        {64, "D5 08 89 03", "{rex2} mov qword [rbx], rax", false},
        {64, "D5 08 8B 43 08", "{rex2} mov rax, qword [rbx+0x8]", false},
        {64, "D5 48 8B 03", "{rex2} mov r16, qword [rbx]", false},
        {64, "D5 00 B0 01", "{rex2} mov al, 0x1", false},
        {64, "66 D5 00 B8 01 00", "{rex2} mov ax, 0x1", false},
        {64, "D5 00 B8 01 00 00 00", "{rex2} mov eax, 0x1", false},
        {64, "D5 01 B8 01 00 00 00", "{rex2} mov r8d, 0x1", false},
        /* ADR-0187 起 32 位 EGPR 有名字：`B8+rd id`（W=0）按 `gpr32`
         * 形式先命中，文本是 `r16d`（与 `mov eax, -0x1` 同口径）。 */
        {64, "D5 10 B8 01 00 00 00", "{rex2} mov r16d, 0x1", false},
        {64, "D5 10 B8 FF FF FF FF", "{rex2} mov r16d, -0x1", false},
        {64, "D5 08 C7 C0 FF FF FF FF", "{rex2} mov rax, -0x1", false},
        {64, "D5 18 C7 C0 FF FF FF FF", "{rex2} mov r16, -0x1", false},
        {64, "D5 08 B8 88 77 66 55 44 33 22 11",
         "{rex2} mov rax, 0x1122334455667788", false},
        {64, "D5 18 B8 88 77 66 55 44 33 22 11",
         "{rex2} mov r16, 0x1122334455667788", false},
        {64, "D5 08 C7 00 01 00 00 00", "{rex2} mov qword [rax], 0x1", false},
        {64, "D5 00 C6 00 01", "{rex2} mov byte [rax], 0x1", false},
        {64, "D5 00 FF E0", "{rex2} jmp rax", false},
        {64, "D5 10 FF E0", "{rex2} jmp r16", false},
        {64, "D5 00 FF 20", "{rex2} jmp qword [rax]", false},
        {64, "D5 00 FF D0", "{rex2} call rax", false},
        {64, "D5 10 FF D0", "{rex2} call r16", false},
        {64, "D5 00 FF 10", "{rex2} call qword [rax]", false},
    /* TC-243 / ADR-0181：传统 push/pop 的 REX2 解码。W=0 与 pushp/popp
     * 的 W=1 形状分属不同 class；文本恒带 `{rex2}`，重编字节不变。 */
        {64, "D5 00 50", "{rex2} push rax", false},
        {64, "D5 00 58", "{rex2} pop rax", false},
        {64, "D5 01 50", "{rex2} push r8", false},
        {64, "D5 01 58", "{rex2} pop r8", false},
        {64, "D5 01 57", "{rex2} push r15", false},
        {64, "D5 01 5F", "{rex2} pop r15", false},
        {64, "D5 10 50", "{rex2} push r16", false},
        {64, "D5 10 58", "{rex2} pop r16", false},
        {64, "D5 11 50", "{rex2} push r24", false},
        {64, "66 D5 00 50", "{rex2} push ax", false},
        {64, "66 D5 00 58", "{rex2} pop ax", false},
        {64, "D5 00 FF 30", "{rex2} push qword [rax]", false},
        {64, "D5 00 8F 00", "{rex2} pop qword [rax]", false},
        {64, "66 D5 00 FF 30", "{rex2} push word [rax]", false},
        {64, "66 D5 00 8F 00", "{rex2} pop word [rax]", false},
    /* TC-246 / ADR-0184：EGPR 内存基址的 REX2 形式（B4/X4 进 payload）。 */
        {64, "D5 10 FF 30", "{rex2} push qword [r16]", false},
    /* TC-244 / ADR-0182：M0=1（0F 映射）与同族 REX2 解码。 */
        {64, "D5 08 85 D8", "{rex2} test rax, rbx", false},
        {64, "D5 48 85 C0", "{rex2} test rax, r16", false},
        {64, "D5 18 85 C0", "{rex2} test r16, rax", false},
        {64, "D5 00 F6 C0 01", "{rex2} test al, 0x1", false},
        {64, "D5 08 F7 C0 01 00 00 00", "{rex2} test rax, 0x1", false},
        {64, "66 D5 00 F7 C0 01 00", "{rex2} test ax, 0x1", false},
        {64, "D5 08 F7 00 01 00 00 00", "{rex2} test qword [rax], 0x1",
         false},
        {64, "D5 88 AF C3", "{rex2} imul rax, rbx", false},
        {64, "D5 98 AF C0", "{rex2} imul rax, r16", false},
        {64, "D5 C8 AF C0", "{rex2} imul r16, rax", false},
        {64, "D5 D8 AF C1", "{rex2} imul r16, r17", false},
        {64, "66 D5 80 AF C3", "{rex2} imul ax, bx", false},
        {64, "D5 88 AF 03", "{rex2} imul rax, qword [rbx]", false},
        {64, "D5 08 F7 E8", "{rex2} imul rax", false},
        {64, "D5 58 69 C0 34 12 00 00",
         "{rex2} imul r16, r16, 0x1234", false},
        {64, "D5 08 69 C0 01 00 00 00",
         "{rex2} imul rax, rax, strict dword 0x1", false},
        {64, "D5 08 F7 E0", "{rex2} mul rax", false},
        {64, "D5 18 F7 E0", "{rex2} mul r16", false},
        {64, "D5 18 F7 F0", "{rex2} div r16", false},
        {64, "D5 18 F7 F8", "{rex2} idiv r16", false},
        {64, "D5 80 22 C0", "{rex2} mov cr0, rax", false},
        {64, "D5 90 22 C0", "{rex2} mov cr0, r16", false},
        {64, "D5 80 20 C0", "{rex2} mov rax, cr0", false},
        {64, "D5 90 20 C0", "{rex2} mov r16, cr0", false},
        {64, "D5 80 23 C0", "{rex2} mov dr0, rax", false},
    /* TC-245 / ADR-0183：传统一元与移位的 REX2 解码（W 由宽度决定，
     * 隐式 1 走 D0/D1）。文本恒带 `{rex2}`，重编字节不变。 */
        {64, "D5 08 FF C0", "{rex2} inc rax", false},
        {64, "66 D5 00 FF C0", "{rex2} inc ax", false},
        {64, "D5 00 FE C0", "{rex2} inc al", false},
        {64, "D5 08 FF 00", "{rex2} inc qword [rax]", false},
        {64, "D5 18 FF C0", "{rex2} inc r16", false},
        {64, "D5 00 FF C8", "{rex2} dec eax", false},
        {64, "D5 00 FE C8", "{rex2} dec al", false},
        {64, "D5 18 FF C8", "{rex2} dec r16", false},
        {64, "D5 08 F7 D8", "{rex2} neg rax", false},
        {64, "66 D5 00 F7 D8", "{rex2} neg ax", false},
        {64, "D5 00 F6 D8", "{rex2} neg al", false},
        {64, "D5 18 F7 D8", "{rex2} neg r16", false},
        {64, "D5 08 F7 D0", "{rex2} not rax", false},
        {64, "66 D5 00 F7 D0", "{rex2} not ax", false},
        {64, "D5 00 F6 D0", "{rex2} not al", false},
        {64, "D5 18 F7 D0", "{rex2} not r16", false},
        {64, "D5 08 D3 E0", "{rex2} shl rax, cl", false},
        {64, "D5 08 D1 E0", "{rex2} shl rax, 1", false},
        {64, "D5 08 C1 E0 02", "{rex2} shl rax, 0x2", false},
        {64, "D5 00 D0 E0", "{rex2} shl al, 1", false},
        {64, "D5 08 C1 20 02", "{rex2} shl qword [rax], 0x2", false},
        {64, "66 D5 00 D1 28", "{rex2} shr word [rax], 1", false},
        {64, "D5 00 D3 38", "{rex2} sar dword [rax], cl", false},
        {64, "D5 18 D3 E0", "{rex2} shl r16, cl", false},
        {64, "D5 18 D1 E0", "{rex2} shl r16, 1", false},
        {64, "D5 18 C1 E8 03", "{rex2} shr r16, 0x3", false},
        {64, "D5 18 D3 F8", "{rex2} sar r16, cl", false},
        /* sal 与 shl 同编码，解码按行序首匹配渲染成 shl。 */
        {64, "D5 18 C1 E0 02", "{rex2} shl r16, 0x2", false},
        {64, "D5 00 C1 C0 02", "{rex2} rol eax, 0x2", false},
        {64, "D5 00 C0 C8 03", "{rex2} ror al, 0x3", false},
        {64, "D5 18 D1 C0", "{rex2} rol r16, 1", false},
        {64, "D5 18 D3 C8", "{rex2} ror r16, cl", false},
        {64, "D5 08 D1 D0", "{rex2} rcl rax, 1", false},
        {64, "66 D5 00 D3 D8", "{rex2} rcr ax, cl", false},
        {64, "D5 18 C1 D0 03", "{rex2} rcl r16, 0x3", false},
        {64, "D5 18 D3 D8", "{rex2} rcr r16, cl", false},
        {64, "D5 08 D1 50 08", "{rex2} rcl qword [rax+0x8], 1", false},
        {64, "D5 00 FE 04 24", "{rex2} inc byte [rsp]", false},
        {64, "66 D5 01 FF 0C 24", "{rex2} dec word [r12]", false},
    /* TC-246 / ADR-0184：EGPR 内存基址/变址与 push 立即数。B4/X4 在
     * payload，低 3 位仍在 ModRM/SIB；`[reg*2]` 的压缩结果原样解回。 */
        {64, "D5 18 8B 00", "{rex2} mov rax, qword [r16]", false},
        {64, "D5 18 8B 01", "{rex2} mov rax, qword [r17]", false},
        {64, "D5 18 8B 04 24", "{rex2} mov rax, qword [r20]", false},
        {64, "D5 18 8B 45 00", "{rex2} mov rax, qword [r21]", false},
        {64, "D5 18 8B 40 08", "{rex2} mov rax, qword [r16+0x8]", false},
        {64, "D5 38 8B 04 48", "{rex2} mov rax, qword [r16+r17*2]", false},
        {64, "D5 38 8B 04 60", "{rex2} mov rax, qword [r16+r20*2]", false},
        {64, "D5 28 8B 04 43", "{rex2} mov rax, qword [rbx+r16*2]", false},
        {64, "D5 38 8B 84 A8 34 12 00 00",
         "{rex2} mov rax, qword [r16+r21*4+0x1234]", false},
        {64, "D5 18 89 00", "{rex2} mov qword [r16], rax", false},
        {64, "D5 18 C7 00 01 00 00 00", "{rex2} mov qword [r16], 0x1", false},
        {64, "D5 18 FF 00", "{rex2} inc qword [r16]", false},
        {64, "D5 18 D1 20", "{rex2} shl qword [r16], 1", false},
        {64, "D5 10 8F 00", "{rex2} pop qword [r16]", false},
        {64, "D5 98 AF 00", "{rex2} imul rax, qword [r16]", false},
        {64, "D5 18 85 00", "{rex2} test qword [r16], rax", false},
        {64, "D5 38 8B 04 00", "{rex2} mov rax, qword [r16+r16]", false},
        {64, "D5 28 8B 04 85 00 00 00 00",
         "{rex2} mov rax, qword [r16*4]", false},
        {64, "D5 19 8B 07", "{rex2} mov rax, qword [r31]", false},
        {64, "D5 00 6A 01", "{rex2} push 0x1", false},
        {64, "D5 00 6A 7F", "{rex2} push 0x7f", false},
        {64, "D5 00 68 80 00 00 00", "{rex2} push 0x80", false},
        {64, "D5 00 68 34 12 00 00", "{rex2} push 0x1234", false},
        {64, "D5 00 6A FF", "{rex2} push -0x1", false},
    /* TC-247 / ADR-0185：lea 与 shld/shrd/bt 族的 REX2 解码。 */
        {64, "D5 18 8D 00", "{rex2} lea rax, qword [r16]", false},
        {64, "D5 38 8D 44 48 08",
         "{rex2} lea rax, qword [r16+r17*2+0x8]", false},
        {64, "D5 48 8D 00", "{rex2} lea r16, qword [rax]", false},
        {64, "D5 59 8D 07", "{rex2} lea r16, qword [r31]", false},
        {64, "D5 5C 8D 38", "{rex2} lea r31, qword [r16]", false},
        {64, "D5 00 8D 03", "{rex2} lea eax, dword [rbx]", false},
        {64, "D5 10 8D 00", "{rex2} lea eax, dword [r16]", false},
        {64, "66 D5 10 8D 00", "{rex2} lea ax, word [r16]", false},
        {64, "D5 88 A3 D8", "{rex2} bt rax, rbx", false},
        {64, "D5 C8 A3 C0", "{rex2} bt rax, r16", false},
        {64, "D5 98 A3 C0", "{rex2} bt r16, rax", false},
        {64, "D5 98 BA E0 03", "{rex2} bt r16, 0x3", false},
        {64, "D5 98 BA 20 03", "{rex2} bt qword [r16], 0x3", false},
        {64, "D5 C8 A3 00", "{rex2} bt qword [rax], r16", false},
        {64, "D5 90 A3 00", "{rex2} bt dword [r16], eax", false},
        {64, "66 D5 90 A3 00", "{rex2} bt word [r16], ax", false},
        {64, "D5 B8 A3 04 48", "{rex2} bt qword [r16+r17*2], rax", false},
        {64, "D5 98 AB 00", "{rex2} bts qword [r16], rax", false},
        {64, "D5 E8 AB 04 43", "{rex2} bts qword [rbx+r16*2], r16", false},
        {64, "D5 C8 B3 00", "{rex2} btr qword [rax], r16", false},
        {64, "D5 D8 B3 C0", "{rex2} btr r16, r16", false},
        {64, "D5 D8 BB 00", "{rex2} btc qword [r16], r16", false},
        {64, "D5 98 BA F8 03", "{rex2} btc r16, 0x3", false},
        {64, "D5 88 A5 D8", "{rex2} shld rax, rbx, cl", false},
        {64, "D5 C8 A5 C0", "{rex2} shld rax, r16, cl", false},
        {64, "D5 98 A5 C0", "{rex2} shld r16, rax, cl", false},
        {64, "D5 98 A5 00", "{rex2} shld qword [r16], rax, cl", false},
        {64, "D5 98 A4 00 03", "{rex2} shld qword [r16], rax, 0x3", false},
        {64, "66 D5 80 A4 D8 03", "{rex2} shld ax, bx, 0x3", false},
        {64, "D5 88 AC D8 03", "{rex2} shrd rax, rbx, 0x3", false},
        {64, "D5 98 AD C0", "{rex2} shrd r16, rax, cl", false},
        {64, "D5 C8 AD 00", "{rex2} shrd qword [rax], r16, cl", false},
        {64, "D5 98 AC 00 03", "{rex2} shrd qword [r16], rax, 0x3", false},
    /* TC-248 / ADR-0186：段寄存器 push/pop 的 REX2 解码。payload 0x80 =
     * M0=1、W=0；文本恒带 `{rex2}`，重编字节不变。 */
        {64, "D5 80 A0", "{rex2} push fs", false},
        {64, "D5 80 A1", "{rex2} pop fs", false},
        {64, "D5 80 A8", "{rex2} push gs", false},
        {64, "D5 80 A9", "{rex2} pop gs", false},
        /* W=1（payload 0x88）不是段寄存器 push 的合法形状，整条退 db。 */
        {64, "D5 88 A0", "db 0xD5, 0x88, 0xA0", true},
    /* TC-249 / ADR-0187：32 位 EGPR 地址（r16d–r31d）的 REX2 解码。
     * `0x67` 由 `r16d` 名字隐含表达，B4/X4 仍在 payload。 */
        {64, "67 D5 10 8B 00", "{rex2} mov eax, dword [r16d]", false},
        {64, "67 D5 18 8B 00", "{rex2} mov rax, qword [r16d]", false},
        {64, "67 D5 10 8B 04 24", "{rex2} mov eax, dword [r20d]", false},
        {64, "67 D5 10 8B 45 00", "{rex2} mov eax, dword [r21d]", false},
        {64, "67 D5 30 8B 04 48",
         "{rex2} mov eax, dword [r16d+r17d*2]", false},
        {64, "67 D5 11 8B 07", "{rex2} mov eax, dword [r31d]", false},
        {64, "67 D5 20 8B 04 85 00 00 00 00",
         "{rex2} mov eax, dword [r16d*4]", false},
        {64, "67 D5 10 89 00", "{rex2} mov dword [r16d], eax", false},
        {64, "D5 10 89 C0", "{rex2} mov r16d, eax", false},
        {64, "D5 40 89 C0", "{rex2} mov eax, r16d", false},
        {64, "67 D5 00 8B 03", "{rex2} mov eax, dword [ebx]", false},
    /* TC-250 / ADR-0188：8/16 位 EGPR 名字（r16w–r31w、r16b–r31b）。
     * 16 位由 66 承载（在 D5 前），8 位无额外前缀；payload W=0。 */
        {64, "66 D5 10 89 C0", "{rex2} mov r16w, ax", false},
        {64, "66 D5 40 89 C0", "{rex2} mov ax, r16w", false},
        {64, "66 D5 50 89 C8", "{rex2} mov r16w, r17w", false},
        {64, "66 D5 10 B8 01 00", "{rex2} mov r16w, 0x1", false},
        {64, "66 D5 11 89 C7", "{rex2} mov r31w, ax", false},
        {64, "66 D5 44 89 F8", "{rex2} mov ax, r31w", false},
        {64, "D5 10 88 C0", "{rex2} mov r16b, al", false},
        {64, "D5 40 88 C0", "{rex2} mov al, r16b", false},
        {64, "D5 10 B0 01", "{rex2} mov r16b, 0x1", false},
        {64, "D5 10 B0 FF", "{rex2} mov r16b, -0x1", false},
        {64, "D5 11 88 C7", "{rex2} mov r31b, al", false},
        {64, "D5 44 88 F8", "{rex2} mov al, r31b", false},
        {64, "66 D5 10 01 C0", "{rex2} add r16w, ax", false},
        {64, "66 D5 40 01 C0", "{rex2} add ax, r16w", false},
        {64, "D5 10 00 C0", "{rex2} add r16b, al", false},
        {64, "66 D5 10 FF C0", "{rex2} inc r16w", false},
        {64, "D5 10 FE C0", "{rex2} inc r16b", false},
        {64, "66 D5 40 89 00", "{rex2} mov word [rax], r16w", false},
        {64, "66 D5 40 8B 00", "{rex2} mov r16w, word [rax]", false},
        {64, "D5 40 88 00", "{rex2} mov byte [rax], r16b", false},
        {64, "D5 40 8A 00", "{rex2} mov r16b, byte [rax]", false},
        {64, "67 66 D5 50 8B 40 04",
         "{rex2} mov r16w, word [r16d+0x4]", false},
        {64, "D5 50 8A 00", "{rex2} mov r16b, byte [r16]", false},
        {64, "D5 10 88 E0", "{rex2} mov r16b, spl", false},
        {64, "D5 40 88 C4", "{rex2} mov spl, r16b", false},
        {64, "66 D5 40 8D 00", "{rex2} lea r16w, word [rax]", false},
        {64, "66 D5 90 A3 C0", "{rex2} bt r16w, ax", false},
        {64, "D5 10 84 C0", "{rex2} test r16b, al", false},
        {64, "66 D5 10 81 F8 FF 7F", "{rex2} cmp r16w, 0x7fff", false},
        {64, "66 D5 10 D1 E0", "{rex2} shl r16w, 1", false},
        {64, "66 D5 10 50", "{rex2} push r16w", false},
        {64, "66 D5 10 58", "{rex2} pop r16w", false},
    /* TC-259 / ADR-0196：APX ccmp/ctest（map4 SCC）。byte3 低 4 位是 SCC，
     * P1 的 VEXDEST3/210 是 DFV（位序 OF,SF,ZF,CF）。反解出的助记符用
     * 规范后缀；DFV 按 cf,zf,sf,of 输出，0 写 `{dfv=}`。 */
        {64, "62 F4 84 05 39 D8", "ccmpnz {dfv=} rax, rbx", false},
        {64, "62 F4 8C 05 39 D8", "ccmpnz {dfv=cf} rax, rbx", false},
        {64, "62 F4 FC 05 39 D8", "ccmpnz {dfv=cf,zf,sf,of} rax, rbx",
         false},
        {64, "62 F4 94 04 39 03", "ccmpz {dfv=zf} qword [rbx], rax",
         false},
        {64, "62 F4 04 02 38 03", "ccmpc {dfv=} byte [rbx], al", false},
        {64, "62 6C 84 0F 39 F8", "ccmpg {dfv=} r16, r31", false},
        {64, "62 EC 04 0F 39 C8", "ccmpg {dfv=} r16d, r17d", false},
        {64, "62 EC 05 0F 39 C8", "ccmpg {dfv=} r16w, r17w", false},
        {64, "62 EC 04 0F 38 C8", "ccmpg {dfv=} r16b, r17b", false},
        {64, "62 F4 05 0F 81 3B 34 12", "ccmpg {dfv=} word [rbx], 0x1234",
         false},
        {64, "62 F4 04 0F 83 3B 7F", "ccmpg {dfv=} dword [rbx], 0x7f",
         false},
        {64, "62 F4 CC 0C 81 F8 34 12 00 00",
         "ccmpl {dfv=cf,of} rax, 0x1234", false},
        {64, "62 F4 84 0F 39 03", "ccmpg {dfv=} qword [rbx], rax", false},
        {64, "62 F4 84 0F 3B 03", "ccmpg {dfv=} rax, qword [rbx]", false},
        {64, "62 F4 04 02 3A 03", "ccmpc {dfv=} al, byte [rbx]", false},
        /* 16 个 SCC 的规范后缀。 */
        {64, "62 F4 84 00 39 D8", "ccmpo {dfv=} rax, rbx", false},
        {64, "62 F4 84 01 39 D8", "ccmpno {dfv=} rax, rbx", false},
        {64, "62 F4 84 02 39 D8", "ccmpc {dfv=} rax, rbx", false},
        {64, "62 F4 84 03 39 D8", "ccmpnc {dfv=} rax, rbx", false},
        {64, "62 F4 84 04 39 D8", "ccmpz {dfv=} rax, rbx", false},
        {64, "62 F4 84 05 39 D8", "ccmpnz {dfv=} rax, rbx", false},
        {64, "62 F4 84 06 39 D8", "ccmpna {dfv=} rax, rbx", false},
        {64, "62 F4 84 07 39 D8", "ccmpa {dfv=} rax, rbx", false},
        {64, "62 F4 84 08 39 D8", "ccmps {dfv=} rax, rbx", false},
        {64, "62 F4 84 09 39 D8", "ccmpns {dfv=} rax, rbx", false},
        {64, "62 F4 84 0A 39 D8", "ccmpt {dfv=} rax, rbx", false},
        {64, "62 F4 84 0B 39 D8", "ccmpf {dfv=} rax, rbx", false},
        {64, "62 F4 84 0C 39 D8", "ccmpl {dfv=} rax, rbx", false},
        {64, "62 F4 84 0D 39 D8", "ccmpnl {dfv=} rax, rbx", false},
        {64, "62 F4 84 0E 39 D8", "ccmpng {dfv=} rax, rbx", false},
        {64, "62 F4 84 0F 39 D8", "ccmpg {dfv=} rax, rbx", false},
        /* 常量 spec4 解出的 DFV 与 {dfv=...} 文本等价。 */
        {64, "62 F4 9C 0F 39 D8", "ccmpg {dfv=cf,zf} rax, rbx", false},
        {64, "62 F4 A4 04 39 D8", "ccmpz {dfv=sf} rax, rbx", false},
        /* ctest：rm,reg 与两种立即数宽度。 */
        {64, "62 F4 84 05 85 D8", "ctestnz {dfv=} rax, rbx", false},
        {64, "62 F4 0C 05 84 03", "ctestnz {dfv=cf} byte [rbx], al",
         false},
        {64, "62 F4 84 0F 85 03", "ctestg {dfv=} qword [rbx], rax", false},
        {64, "62 F4 84 0F F7 C0 7F 00 00 00",
         "ctestg {dfv=} rax, 0x7f", false},
        {64, "62 F4 84 04 F7 C0 34 12 00 00",
         "ctestz {dfv=} rax, 0x1234", false},
        {64, "62 F4 04 0C F6 03 7F", "ctestl {dfv=} byte [rbx], 0x7f",
         false},
        {64, "62 F4 05 0C F7 03 34 12", "ctestl {dfv=} word [rbx], 0x1234",
         false},
};

/* 多语句往返：整段装配 → 整段反汇编 → 再装配，比单条更能抓到前缀/宽度
 * 状态串味（前一条的 66 漏到后一条之类）。 */
typedef struct {
    int         bits;
    const char *src;
    /* 反汇编后的文本不含 cpu 指令；需要门控才能重编回同一形式时在此补回。 */
    const char *reasm_prefix;
} RtCase;

static const RtCase RT_CASES[] = {
    {16,
     "mov ax, 0x1234\n"
     "int 0x21\n"
     "nop\n",
     NULL},
    {16,
     "add ax, word [bx+si+0x4]\n"
     "add ax, word [0x1234]\n"
     "mov al, [bx]\n"
     "mov [0x1234], ax\n",
     NULL},
    {16,
     "l1: nop\n"
     "jmp l1\n"
     "jcxz l1\n"
     "loop l1\n",
     NULL},
    {64,
     "mov rax, 1\n"
     "mov eax, 1\n"
     "ret\n",
     NULL},
    {64,
     "addsd xmm0, xmm1\n"
     "addss xmm0, xmm1\n"
     "paddb xmm0, xmm1\n"
     "xorps xmm0, xmm1\n",
     NULL},
    /* TC-165 / ADR-0117：0F 52/53 一族往返，SSE 两操作数与 VEX 三操作数。 */
    {64,
     "rsqrtps xmm0, xmm1\n"
     "rsqrtss xmm2, xmm3\n"
     "rcpps xmm4, [eax]\n"
     "rcpss xmm5, xmm6\n"
     "vrcpss xmm0, xmm1, xmm2\n"
     "vrsqrtps ymm0, ymm1\n",
     NULL},
    /* TC-167 / ADR-0119：0F 38 37 的 W0 形态往返（SSE 两操作数 + VEX 三操作数）。 */
    {64,
     "pcmpgtq xmm0, xmm1\n"
     "pcmpgtq xmm2, [eax]\n"
     "vpcmpgtq xmm0, xmm1, xmm2\n"
     "vpcmpgtq ymm3, ymm4, ymm5\n",
     NULL},
    {64,
     "rep movsb\n"
     "movsq\n"
     "lock add dword [rcx], eax\n",
     NULL},
    /* VEX 整段：L 与 pp 各自独立，前一条的宽度不能串到后一条。 */
    {64,
     "vaddps xmm1, xmm2, xmm3\n"
     "vaddps ymm1, ymm2, ymm3\n"
     "vmovdqa ymm0, ymm1\n"
     "vpsllw xmm1, xmm2, 3\n"
     "bextr eax, ecx, edx\n",
     NULL},
    {64,
     "vmovss dword [rax], xmm1\n"
     "vaddps xmm1, xmm2, [rax+0x10]\n"
     "vaddps xmm1, xmm2, [rbx+rcx*4+0x1234]\n"
     "vzeroupper\n",
     NULL},
    /* TC-170 / ADR-0122：x87 控制字 / BCD / 整数比较族。`fstcw` 的 0x9B
     * 在解码侧仍是独立的 `fwait`（不合成一条），整段要能逐条还原；
     * `fbld`/`fbstp` 走 80 位 `tword`，`ficom`/`ficomp` 靠转义字节分宽度。 */
    {64,
     "fstcw word [rax]\n"
     "fstcw [eax]\n"
     "fbld tword [rax]\n"
     "fbstp tword [rax]\n"
     "ficom word [rax]\n"
     "ficomp dword [rax]\n",
     NULL},
    /* TC-171 / ADR-0123：VEX 遗留移动与 MXCSR 状态族（VEX.128）整段往返。 */
    {64,
     "vmovhlps xmm0, xmm1, xmm2\n"
     "vmovlhps xmm3, xmm4, xmm5\n"
     "vmovhpd xmm6, xmm7, [eax]\n"
     "vmovhpd [eax], xmm0\n"
     "vmovhps xmm1, xmm2, [eax]\n"
     "vmovhps [eax], xmm3\n"
     "vmovlpd xmm4, xmm5, [eax]\n"
     "vmovlpd [eax], xmm6\n"
     "vmovlps xmm7, xmm0, [eax]\n"
     "vmovlps [eax], xmm1\n"
     "vmovntdqa xmm2, [eax]\n"
     "vmaskmovdqu xmm3, xmm4\n"
     "vldmxcsr [eax]\n"
     "vstmxcsr [eax]\n",
     NULL},
    /* TC-172 / ADR-0124：系统新指令小族整段往返。rdpid/lkgs 的宽度别名
     * 解码为规范写法（r64/r32），重装配字节不变。 */
    {64,
     "rdpid eax\n"
     "rdpid rax\n"
     "rdpid r8\n"
     "cldemote [eax]\n"
     "cldemote [rax]\n"
     "movdiri [eax], eax\n"
     "movdiri [rax], rax\n"
     "movdiri [rax], r8\n"
     "ptwrite eax\n"
     "ptwrite rax\n"
     "senduipi rax\n"
     "umwait eax\n"
     "tpause eax\n"
     "lkgs eax\n"
     "lkgs ax\n"
     "lkgs word [rax]\n"
     "lkgs [eax]\n",
     NULL},
    /* TC-174 / ADR-0126：操作数即地址的三条指令。地址尺寸前缀与寄存器
     * 宽度逐条还原；16/32 位模式按默认地址尺寸选择 r16/r32。 */
    {64,
     "umonitor eax\n"
     "umonitor rax\n"
     "movdir64b rax, [rbx]\n"
     "movdir64b eax, [ebx]\n"
     "enqcmd rax, [rbx]\n"
     "enqcmd eax, [ebx]\n"
     "enqcmds rax, [rbx]\n"
     "enqcmds eax, [ebx]\n",
     NULL},
    {32,
     "umonitor eax\n"
     "umonitor ax\n"
     "movdir64b eax, [ebx]\n"
     "movdir64b ax, [bx]\n"
     "enqcmd eax, [ebx]\n"
     "enqcmd ax, [bx]\n",
     NULL},
    {16,
     "umonitor ax\n"
     "umonitor eax\n"
     "movdir64b ax, [bx]\n"
     "movdir64b eax, [ebx]\n"
     "enqcmd ax, [bx]\n"
     "enqcmd eax, [ebx]\n",
     NULL},
    /* TC-185 / ADR-0129：AVX-512 整数补口。覆盖寄存器、disp8×N、
     * 广播、掩码与立即数五种形态，整段往返必须逐字节一致。 */
    {64,
     "vpandq zmm0, zmm1, zmm2\n"
     "vpandnq ymm0, ymm1, ymm2\n"
     "vporq xmm0, xmm1, xmm2\n"
     "vpxorq zmm0{k2}{z}, zmm1, zmm2\n"
     "vpandq zmm0, zmm1, [rax+0x40]\n"
     "vpandq zmm0, zmm1, [rax+8]{1to8}\n"
     "vpermw zmm0, zmm1, zmm2\n"
     "vpermw xmm0, xmm1, [rax+0x10]\n"
     "vpcompressb [rax]{k1}, xmm0\n"
     "vpcompressb xmm0{k1}{z}, xmm1\n"
     "vpcompressw [rax+0x20]{k1}, xmm2\n"
     "vpexpandb xmm0{k1}{z}, [rax+0x10]\n"
     "vpexpandw zmm0{k1}{z}, [rax+0x20]\n"
     "vpopcntb xmm0, xmm1\n"
     "vpopcntw zmm0, zmm1\n"
     "vpopcntd xmm0{k1}{z}, [rax+0x10]\n"
     "vpopcntq zmm0, zmm1\n"
     "vpdpbusd xmm0, xmm1, xmm2\n"
     "vpdpbusd zmm0, zmm1, [rax+0x40]\n"
     "vpdpbusd zmm0, zmm1, [rax+4]{1to16}\n"
     "vpdpwssds zmm0, zmm1, zmm2\n"
     "vpshldw xmm0, xmm1, xmm2, 3\n"
     "vpshldd xmm0, xmm1, xmm2, 3\n"
     "vpshldq xmm0, xmm1, xmm2, 3\n"
     "vpshrdw xmm0, xmm1, xmm2, 3\n"
     "vpshrdd xmm0, xmm1, xmm2, 3\n"
     "vpshrdq xmm0, xmm1, xmm2, 3\n"
     "vpshldvw xmm0, xmm1, xmm2\n"
     "vpshldvd zmm0, zmm1, [rax+0x40]\n"
     "vpshldvq xmm0, xmm1, xmm2\n"
     "vpshrdvw xmm0, xmm1, xmm2\n"
     "vpshrdvd xmm0, xmm1, xmm2\n"
     "vpshrdvq xmm0, xmm1, xmm2\n",
     NULL},
    /* TC-186 / ADR-0130：AVX-512 浮点补口。插入/抽取的 L1/L2 载体、
     * disp8×16/32、修约广播与标量元素压缩都要逐字节往返。 */
    {64,
     "vinsertf32x4 zmm0, zmm1, xmm2, 1\n"
     "vinsertf32x4 zmm0, zmm1, [rax+0x10], 1\n"
     "vinsertf32x8 zmm0, zmm1, [rax+0x20], 2\n"
     "vinsertf64x4 zmm0, zmm1, ymm2, 2\n"
     "vinserti32x4 zmm0, zmm1, xmm2, 3\n"
     "vinserti32x8 zmm0, zmm1, ymm2, 3\n"
     "vinserti64x2 ymm0, ymm1, xmm2, 1\n"
     "vinserti64x2 zmm0, zmm1, [rax+0x10], 1\n"
     "vinserti64x4 zmm0, zmm1, ymm2, 1\n"
     "vextractf32x4 xmm0, zmm1, 1\n"
     "vextractf32x4 [rax+0x10], zmm1, 1\n"
     "vextractf32x8 ymm0, zmm1, 1\n"
     "vextractf64x4 ymm0, zmm1, 1\n"
     "vextracti32x4 xmm0, zmm1, 1\n"
     "vextracti32x8 ymm0, zmm1, 1\n"
     "vextracti64x2 xmm0, ymm1, 1\n"
     "vextracti64x4 ymm0, zmm1, 1\n"
     "vfixupimmps zmm0, zmm1, zmm2, 3\n"
     "vfixupimmps zmm0, zmm1, [rax+0x40], 3\n"
     "vfixupimmps zmm0, zmm1, [rax+0x40]{1to16}, 3\n"
     "vfixupimmpd zmm0, zmm1, [rax+0x40]{1to8}, 3\n"
     "vrcp14ss xmm0, xmm1, [rax+4]\n"
     "vrcp14sd xmm0, xmm1, [rax+8]\n"
     "vrsqrt14ss xmm0, xmm1, xmm2\n"
     "vrsqrt14sd xmm0, xmm1, [rax+8]\n",
     NULL},
    /* TC-187 / ADR-0131：标量浮点六行 + BUG-037 的 sd 元组（T8）往返。 */
    {64,
     "vfixupimmss xmm0, xmm1, xmm2, 3\n"
     "vfixupimmss xmm0, xmm1, [rax+0x4], 3\n"
     "vfixupimmsd xmm0, xmm1, [rax+0x8], 3\n"
     "vfpclassss k1, xmm2, 3\n"
     "vfpclasssd k1, [rax+0x40], 3\n"
     "vgetmantss xmm0, xmm1, [rax+0x4], 3\n"
     "vgetmantsd xmm0, xmm1, [rax+0x8], 3\n"
     "vrcp28sd xmm0, xmm1, [rax+0x8]\n"
     "vrsqrt28sd xmm0, xmm1, [rax+0x40]\n",
     NULL},
    /* TC-188 / ADR-0132：VEX 修约与 EVEX 无符号转换（含 ER/SAE 装饰符）。 */
    {64,
     "vroundss xmm0, xmm1, xmm2, 3\n"
     "vroundss xmm0, xmm1, [rax+4], 3\n"
     "vroundsd xmm0, xmm1, [rax+8], 3\n"
     "vroundps ymm0, ymm1, 3\n"
     "vroundpd xmm0, xmm1, 3\n"
     "vcvtss2usi eax, [rax+4]\n"
     "vcvtsd2usi rax, xmm0\n"
     "vcvttss2usi rax, xmm0, {sae}\n"
     "vcvtsd2usi eax, xmm0, {rn-sae}\n",
     NULL},
    /* TC-066：x87 的 WAIT 变体（`fstsw`/`fstenv`）的 0x9B 在解码侧是一条
     * 独立的 `fwait`，整段要能逐条还原。同段还压了 `pause`（F3 是模式
     * 字节而不是重复前缀）与 `repe cmpsb`（重复前缀的写法按族分）。 */
    {64,
     "fstsw ax\n"
     "fstenv [rax]\n"
     "pause\n"
     "repe cmpsb\n"
     "rep movsb\n",
     NULL},
    /* TC-189 / ADR-0133：EVEX map 5/6 与 FP16/BF16 的整段往返，含 T2 广播
     * 与标量、嵌入舍入/SAE、高位寄存器。 */
    {64,
     "vaddph zmm1, zmm2, zmm3\n"
     "vaddph zmm1, zmm2, word [rax+4]{1to32}\n"
     "vaddph zmm16, zmm17, zmm18\n"
     "vsubph ymm1, ymm2, ymm3\n"
     "vmulph xmm1, xmm2, xmm3\n"
     "vdivph zmm1, zmm2, zmm3\n"
     "vmaxph zmm1{sae}, zmm2, zmm3\n"
     "vminph zmm1, zmm2, zmm3\n"
     "vsqrtph zmm1, word [rax+2]{1to32}\n"
     "vaddsh xmm1{rn-sae}, xmm2, xmm3\n"
     "vaddsh xmm16, xmm17, xmm18\n"
     "vsubsh xmm1, xmm2, word [rax]\n"
     "vmulsh xmm1, xmm2, word [rax+4]\n"
     "vdivsh xmm1, xmm2, xmm3\n"
     "vmaxsh xmm1{sae}, xmm2, xmm3\n"
     "vminsh xmm1, xmm2, word [rax+2]\n"
     "vsqrtsh xmm1, xmm2, word [rax+4]\n"
     "vdpbf16ps zmm1, zmm2, dword [rax+4]{1to16}\n"
     "vdpbf16ps ymm1, ymm2, ymm3\n"
     "vdpbf16ps xmm1, xmm2, xmm3\n",
     NULL},
    /* TC-190 / ADR-0134：FP16 向量转换整段往返（22 个助记符各一条）。 */
    {64,
     "vcvtph2psx zmm0{sae}, ymm1\n"
     "vcvtph2dq zmm0{rn-sae}, ymm1\n"
     "vcvtph2udq zmm0{rn-sae}, ymm1\n"
     "vcvttph2dq zmm0{sae}, ymm1\n"
     "vcvttph2udq zmm0{sae}, ymm1\n"
     "vcvtph2pd zmm0{sae}, xmm1\n"
     "vcvtph2qq zmm0{rn-sae}, xmm1\n"
     "vcvtph2uqq zmm0{rn-sae}, xmm1\n"
     "vcvttph2qq zmm0{sae}, xmm1\n"
     "vcvttph2uqq zmm0{sae}, xmm1\n"
     "vcvtph2w zmm0{rn-sae}, zmm1\n"
     "vcvtph2uw zmm0{rn-sae}, zmm1\n"
     "vcvtw2ph zmm0{rn-sae}, zmm1\n"
     "vcvtuw2ph zmm0{rn-sae}, zmm1\n"
     "vcvttph2w zmm0{sae}, zmm1\n"
     "vcvttph2uw zmm0{sae}, zmm1\n"
     "vcvtps2phx ymm0{rn-sae}, zmm1\n"
     "vcvtdq2ph ymm0{rn-sae}, zmm1\n"
     "vcvtudq2ph ymm0{rn-sae}, zmm1\n"
     "vcvtpd2ph xmm0{rn-sae}, zmm1\n"
     "vcvtqq2ph xmm0{rn-sae}, zmm1\n"
     "vcvtuqq2ph xmm0{rn-sae}, zmm1\n",
     NULL},
    /* TC-191 / ADR-0134：FP16 FMA 整段往返（30 个助记符各一条）。 */
    {64,
     "vfmadd132ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmsub132ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfnmadd132ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfnmsub132ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmaddsub132ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmsubadd132ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmadd132sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfmsub132sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfnmadd132sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfnmsub132sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfmadd213ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmsub213ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfnmadd213ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfnmsub213ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmaddsub213ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmsubadd213ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmadd213sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfmsub213sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfnmadd213sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfnmsub213sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfmadd231ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmsub231ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfnmadd231ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfnmsub231ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmaddsub231ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmsubadd231ph zmm0{rn-sae}, zmm1, zmm2\n"
     "vfmadd231sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfmsub231sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfnmadd231sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vfnmsub231sh xmm0{rn-sae}, xmm1, xmm2\n",
     NULL},
    /* TC-192 / ADR-0135：FP16 标量转换整段往返（10 个助记符各一条）。 */
    {64,
     "vcvtsh2ss xmm0{sae}, xmm1, xmm2\n"
     "vcvtss2sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vcvtsh2sd xmm0{sae}, xmm1, xmm2\n"
     "vcvtsd2sh xmm0{rn-sae}, xmm1, xmm2\n"
     "vcvtsh2si eax{rn-sae}, xmm1\n"
     "vcvtsh2usi rax{rn-sae}, xmm1\n"
     "vcvttsh2si eax{sae}, xmm1\n"
     "vcvttsh2usi rax{sae}, xmm1\n"
     "vcvtsi2sh xmm0{rn-sae}, xmm1, eax\n"
     "vcvtusi2sh xmm0{rn-sae}, xmm1, rax\n",
     NULL},
    /* TC-193 / ADR-0136：26 个助记符整段往返。 */
    {64,
     "vcvt2ps2phx zmm0, zmm1, zmm2\n"
     "vcvthf82ph zmm0, ymm1\n"
     "vcvtph2hf8 ymm0, zmm1\n"
     "vcvtph2hf8s ymm0, zmm1\n"
     "vcvtph2bf8 ymm0, zmm1\n"
     "vcvtph2bf8s ymm0, zmm1\n"
     "vcvt2ph2hf8 zmm0, zmm1, zmm2\n"
     "vcvt2ph2hf8s zmm0, zmm1, zmm2\n"
     "vcvt2ph2bf8 zmm0, zmm1, zmm2\n"
     "vcvt2ph2bf8s zmm0, zmm1, zmm2\n"
     "vcvtbiasph2hf8 ymm0, zmm1, zmm2\n"
     "vcvtbiasph2hf8s ymm0, zmm1, zmm2\n"
     "vcvtbiasph2bf8 ymm0, zmm1, zmm2\n"
     "vcvtbiasph2bf8s ymm0, zmm1, zmm2\n"
     "vcvtph2ibs zmm0{rn-sae}, zmm1\n"
     "vcvtph2iubs zmm0{rn-sae}, zmm1\n"
     "vcvttph2ibs zmm0{sae}, zmm1\n"
     "vcvttph2iubs zmm0{sae}, zmm1\n"
     "vcvtps2ibs zmm0{rn-sae}, zmm1\n"
     "vcvtps2iubs zmm0{rn-sae}, zmm1\n"
     "vcvttps2ibs zmm0{sae}, zmm1\n"
     "vcvttps2iubs zmm0{sae}, zmm1\n"
     "vcvtbf162ibs zmm0, zmm1\n"
     "vcvtbf162iubs zmm0, zmm1\n"
     "vcvttbf162ibs zmm0, zmm1\n"
     "vcvttbf162iubs zmm0, zmm1\n",
     NULL},
    /* TC-194 / ADR-0137：8 个助记符整段往返。 */
    {64,
     "vcvtne2ps2bf16 zmm0, zmm1, zmm2\n"
     "vcvtneps2bf16 ymm0, zmm1\n"
     "vcvtneebf162ps xmm0, [rax]\n"
     "vcvtneobf162ps ymm0, [rax]\n"
     "vcvtneeph2ps xmm0, [rax]\n"
     "vcvtneoph2ps ymm0, [rax]\n"
     "vbcstnebf162ps xmm0, word [rax]\n"
     "vbcstnesh2ps ymm0, word [rax]\n",
     NULL},
    /* TC-195 / ADR-0138：AVX10.2 浮点非转换整段往返。 */
    {64,
     "vaddbf16 zmm0, zmm1, zmm2\n"
     "vaddbf16 zmm0{k1}{z}, zmm1, word [rax]{1to32}\n"
     "vminmaxps zmm0, zmm1, zmm2, 0x1\n"
     "vminmaxsh xmm0{sae}, xmm1, xmm2, 0x1\n"
     "vfpclassbf16 k1, zmm0, 0x1\n"
     "vcomxsh xmm0, xmm1\n"
     "vucomxsd xmm0{sae}, xmm1\n",
     NULL},
    /* TC-196 / ADR-0139：AVX10.2 整数 VNNI 与媒体整段往返。 */
    {64,
     "vpdpbssd zmm0, zmm1, zmm2\n"
     "vpdpbssd zmm0{k1}{z}, zmm1, dword [rax]{1to16}\n"
     "vpdpwsud zmm0, zmm1, zmm2\n"
     "vdpphps zmm0, zmm1, dword [rax]{1to16}\n"
     "vmpsadbw xmm0, xmm1, xmm2, 0x1\n"
     "vmpsadbw ymm0{k1}, ymm1, ymm2, 0x1\n",
     NULL},
    /* TC-197 / ADR-0140：AVX-512 FP16 遗留非转换整段往返。 */
    {64,
     "vcomish xmm0, xmm1\n"
     "vcomish xmm0{sae}, xmm1\n"
     "vucomish xmm0, xmm1\n"
     "vreduceph zmm0, zmm1, 0x1\n"
     "vreduceph zmm0, word [rax]{1to32}, 0x1\n"
     "vreducesh xmm0, xmm0, xmm1, 0x1\n"
     "vrndscaleph zmm0, zmm1, 0x1\n"
     "vrndscalesh xmm0, xmm0, xmm1, 0x1\n"
     "vfcmulcsh xmm0, xmm1, xmm2\n"
     "vfcmulcph zmm0, zmm1, zmm2\n"
     "vfmulcph zmm0{k1}{z}, zmm1, zmm2\n",
     NULL},
    /* TC-203 / ADR-0146：AVX-512 FP16 遗留非转换第二批整段往返。 */
    {64,
     "vgetexpph zmm0, zmm1\n"
     "vgetexpph zmm0{sae}, zmm1\n"
     "vgetexpph zmm0, word [rax]{1to32}\n"
     "vgetexpsh xmm0, xmm1, xmm2\n"
     "vgetexpsh xmm0{sae}, xmm1, xmm2\n"
     "vscalefph zmm0{rn-sae}, zmm1, zmm2\n"
     "vscalefsh xmm0, xmm1, xmm2\n"
     "vrcpph zmm0, zmm1\n"
     "vrcpsh xmm0, xmm1\n"
     "vrsqrtph zmm0, zmm1\n"
     "vrsqrtsh xmm0, xmm1\n"
     "vfpclassph k1, zmm0, 0x1\n"
     "vfpclassph k1, word [rax]{1to32}, 0x1\n"
     "vfpclasssh k1, xmm0, 0x1\n"
     "vmovsh xmm0, xmm1, xmm2\n"
     "vmovsh xmm1{k1}{z}, xmm2, xmm3\n"
     "vmovsh xmm0, word [rax]\n"
     "vmovsh word [rax], xmm0\n"
     "vmovsh word [rax]{k1}, xmm1\n",
     NULL},
    /* TC-255 / ADR-0192：vgetexpss/sd 三操作数 NDS 整段往返；末行是旧
     * 两操作数写法的字节，按 NDS 重解为 xmm0 源后仍原样往返。 */
    {64,
     "vgetexpss xmm0, xmm1, xmm2\n"
     "vgetexpss xmm0, xmm1, dword [rax]\n"
     "vgetexpsd xmm3, xmm4, xmm5\n"
     "vgetexpsd xmm3, xmm4, qword [rax]\n"
     "vgetexpss xmm0, xmm0, xmm1\n",
     NULL},
    /* TC-256 / ADR-0193：标量 reduce/rndscale 三操作数 NDS 整段往返；
     * 末两行是旧三操作数字节的再汇编形式（vvvv=0 即 xmm0 源）。 */
    {64,
     "vreducess xmm0, xmm1, xmm2, 3\n"
     "vreducess xmm0, xmm1, dword [rax], 3\n"
     "vreducesd xmm3, xmm4, xmm5, 2\n"
     "vrndscaless xmm0, xmm1, xmm2, 1\n"
     "vrndscalesd xmm3, xmm4, xmm5, 4\n"
     "vreducess xmm0, xmm0, xmm1, 3\n"
     "vrndscaless xmm0, xmm0, xmm1, 1\n",
     NULL},
    /* TC-204 / ADR-0147：AVX-512 FP16 收尾补码整段往返。 */
    {64,
     "vgetmantph xmm0, xmm1, 0x0\n"
     "vgetmantph ymm2, ymm3, 0x3\n"
     "vgetmantph zmm4, zmm5, 0x5\n"
     "vgetmantph zmm0{sae}, zmm1, 0x5\n"
     "vgetmantph ymm1{k3}{z}, ymm2, 0x1\n"
     "vgetmantph zmm0, word [rax]{1to32}, 0x2\n"
     "vgetmantsh xmm0, xmm1, xmm2, 0x0\n"
     "vgetmantsh xmm0{sae}, xmm1, xmm2, 0x0\n"
     "vgetmantsh xmm0, xmm1, word [rax], 0x3\n"
     "vgetmantsh xmm3{k2}, xmm4, word [rax], 0x3\n"
     "vcmpph k1, xmm2, xmm3, 0x0\n"
     "vcmpph k2, ymm3, ymm4, 0x1\n"
     "vcmpph k3, zmm4, zmm5, 0x2\n"
     "vcmpph k3{sae}, zmm4, zmm5, 0x2\n"
     "vcmpph k4, zmm6, word [rax]{1to32}, 0x3\n"
     "vcmpph k2, ymm3, word [rax]{1to16}, 0x1\n"
     "vcmpph k1{k2}, xmm2, xmm3, 0x4\n"
     "vcmpsh k1, xmm2, xmm3, 0x0\n"
     "vcmpsh k1{sae}, xmm2, xmm3, 0x5\n"
     "vcmpsh k1, xmm2, word [rax], 0x0\n"
     "vcmpsh k1{k2}, xmm2, word [rax], 0x5\n",
     NULL},
    /* TC-198 / ADR-0141：HINT_NOP 整段往返，跨 opcode 组防前缀串味。 */
    {64,
     "hint_nop21 ax\n"
     "hint_nop21 eax\n"
     "hint_nop21 rax\n"
     "hint_nop21 word [rax]\n"
     "hint_nop23 eax\n"
     "hint_nop24 ax\n"
     "hint_nop31 eax\n"
     "hint_nop32 ax\n"
     "hint_nop39 eax\n"
     "hint_nop40 ax\n"
     "hint_nop43 rax\n",
     NULL},
    /* TC-199 / ADR-0142：XSAVE64 + MOVRS 整段往返，跨 0FAE/0FC7/0F38。 */
    {64,
     "xsaveopt64 [rax]\n"
     "xsavec64 [rax]\n"
     "xsaves64 [rax]\n"
     "xrstors64 [rax]\n"
     "prefetchit0 [rax]\n"
     "prefetchit1 [rax]\n"
     "prefetchrst2 [rax]\n"
     "movrs al, byte [ebx]\n"
     "movrs ax, word [ebx]\n"
     "movrs eax, dword [ebx]\n"
     "movrs rax, qword [rbx]\n",
     NULL},
    /* TC-201 / ADR-0144：三组 VEX VNNI 各自整段往返；反汇编文本不保留
     * cpu 指令，重编时用 reasm_prefix 恢复同一能力门控。 */
    {64,
     "cpu avxvnni\n"
     "vpdpbusd xmm0, xmm1, xmm2\n"
     "vpdpwssd ymm0, ymm1, ymm2\n",
     "cpu avxvnni\n"},
    {64,
     "cpu avxvnniint8\n"
     "vpdpbssd xmm0, xmm1, xmm2\n"
     "vpdpbuuds ymm0, ymm1, ymm2\n",
     "cpu avxvnniint8\n"},
    {64,
     "cpu avxvnniint16\n"
     "vpdpwsud xmm0, xmm1, xmm2\n"
     "vpdpwuuds ymm0, ymm1, ymm2\n",
     "cpu avxvnniint16\n"},
    /* TC-202 / ADR-0145：新形态只由 avx10-2 放行，重编需恢复门控。 */
    {64,
     "cpu avx10-2\n"
     "vmovd xmm0, xmm1\n"
     "vmovw xmm0, xmm1\n"
     "vmovw xmm0, ax\n"
     "vmovw ax, xmm0\n",
     "cpu avx10-2\n"},
    /* TC-207 / ADR-0150：掩码 VMOVW 加载方向整段往返，重编需恢复门控。 */
    {64,
     "cpu avx10-2\n"
     "vmovw xmm0{k1}, ax\n"
     "vmovw xmm0{k1}{z}, ax\n"
     "vmovw xmm1{k1}{z}, word [rax]\n"
     "vmovw xmm0{k3}{z}, r9w\n",
     "cpu avx10-2\n"},
    /* TC-205 / ADR-0148：AVX10.2 饱和转换与 AVX-512F 无符号转换整段往返；
     * `cpu avx10-2` 经 avx10-1 继承 avx512f/avx512vl，两条 0F 行也一并放行。 */
    {64,
     "cpu avx10-2\n"
     "vcvttpd2dqs xmm0, xmm1\n"
     "vcvttpd2dqs ymm0, zmm1\n"
     "vcvttpd2dqs ymm0{sae}, zmm1\n"
     "vcvttpd2dqs ymm0, qword [rax]{1to8}\n"
     "vcvttpd2qqs zmm0, zmm1\n"
     "vcvttpd2udqs ymm0, zmm1\n"
     "vcvttpd2uqqs zmm0, qword [rax]{1to8}\n"
     "vcvttps2dqs zmm0{sae}, zmm1\n"
     "vcvttps2qqs zmm0, ymm1\n"
     "vcvttps2udqs zmm0, dword [rax]{1to16}\n"
     "vcvttps2uqqs zmm0, ymm1\n"
     "vcvttsd2sis rax{sae}, xmm1\n"
     "vcvttsd2usis eax, xmm1\n"
     "vcvttss2sis eax, xmm1\n"
     "vcvttss2usis rax, dword [rax]\n"
     "vcvtps2udq zmm0{rn-sae}, zmm1\n"
     "vcvtps2udq zmm0, dword [rax]{1to16}\n"
     "vcvttps2udq xmm0, xmm1\n",
     "cpu avx10-2\n"},
    /* TC-206 / ADR-0149：HINT_NOP 前半段整段往返，跨 0F18/0F19/0F1A 三组。 */
    {64,
     "hint_nop1 ax\n"
     "hint_nop1 eax\n"
     "hint_nop1 rax\n"
     "hint_nop1 word [rax]\n"
     "hint_nop4 word [rax]\n"
     "hint_nop5 dword [rax]\n"
     "hint_nop8 word [rax]\n"
     "hint_nop15 eax\n"
     "hint_nop16 rax\n"
     "hint_nop20 ax\n",
     NULL},
    /* TC-209 / ADR-0152：HINT_NOP 收尾整段往返，跨 0F18/0F1D/0F1E/0F1F 四组。 */
    {64,
     "hint_nop0 ax\n"
     "hint_nop0 eax\n"
     "hint_nop0 rax\n"
     "hint_nop0 word [rax]\n"
     "hint_nop0 dword [rax]\n"
     "hint_nop44 ax\n"
     "hint_nop44 rax\n"
     "hint_nop44 dword [rax]\n"
     "hint_nop48 ax\n"
     "hint_nop48 eax\n"
     "hint_nop55 ax\n"
     "hint_nop56 ax\n"
     "hint_nop56 eax\n"
     "hint_nop56 dword [rax]\n"
     "hint_nop63 rax\n"
     "hint_nop63 word [rax]\n",
     NULL},
    /* TC-210 / ADR-0153：XOP（TBM/LWP）整段往返，覆盖两种宽度与内存形。 */
    {64,
     "blcfill eax, ebx\n"
     "blcfill rax, rbx\n"
     "blcfill eax, dword [rax]\n"
     "blci eax, ebx\n"
     "blcic eax, ebx\n"
     "blcmsk eax, ebx\n"
     "blcs eax, ebx\n"
     "blsfill eax, ebx\n"
     "blsic eax, ebx\n"
     "t1mskc eax, ebx\n"
     "tzmsk eax, ebx\n"
     "llwpcb eax\n"
     "llwpcb rax\n"
     "slwpcb eax\n"
     "slwpcb rax\n",
     NULL},
    /* TC-212 / ADR-0154：XOP 向量族整段往返，覆盖 rmv/rvm/imm8 与两宽度。 */
    {64,
     "vfrczps xmm0, xmm1\n"
     "vfrczps ymm0, ymm1\n"
     "vfrczpd xmm0, xmm1\n"
     "vfrczss xmm0, xmm1\n"
     "vfrczsd xmm0, xmm1\n"
     "vphaddbw xmm0, xmm1\n"
     "vphadddq xmm0, xmm1\n"
     "vphaddudq xmm0, xmm1\n"
     "vphsubbw xmm0, xmm1\n"
     "vphsubdq xmm0, xmm1\n"
     "vprotb xmm0, xmm1, xmm2\n"
     "vprotb xmm0, xmm1, [rax]\n"
     "vprotb xmm0, [rax], xmm1\n"
     "vprotb xmm0, xmm1, 5\n"
     "vprotw xmm0, xmm1, xmm2\n"
     "vprotd xmm0, xmm1, 5\n"
     "vprotq xmm0, xmm1, xmm2\n"
     "vpshab xmm0, xmm1, xmm2\n"
     "vpshab xmm0, xmm1, [rax]\n"
     "vpshaw xmm0, xmm1, xmm2\n"
     "vpshad xmm0, xmm1, xmm2\n"
     "vpshaq xmm0, xmm1, xmm2\n"
     "vpshlb xmm0, xmm1, xmm2\n"
     "vpshlw xmm0, xmm1, xmm2\n"
     "vpshld xmm0, xmm1, xmm2\n"
     "vpshlq xmm0, xmm1, xmm2\n",
     NULL},
    /* TC-213 / ADR-0155：XOP 比较族整段往返（8 个 map 8 谓词 + 内存第三源）。 */
    {64,
     "vpcomb xmm0, xmm1, xmm2, 3\n"
     "vpcomw xmm0, xmm1, xmm2, 3\n"
     "vpcomd xmm0, xmm1, xmm2, 3\n"
     "vpcomq xmm0, xmm1, xmm2, 3\n"
     "vpcomub xmm0, xmm1, xmm2, 3\n"
     "vpcomuw xmm0, xmm1, xmm2, 3\n"
     "vpcomud xmm0, xmm1, xmm2, 3\n"
     "vpcomuq xmm0, xmm1, xmm2, 3\n"
     "vpcomb xmm0, xmm1, [rax], 3\n",
     NULL},
    /* TC-214 / ADR-0156：XOP /is4 四操作数族整段往返（W0/W1、内存、ymm）。 */
    {64,
     "vpcmov xmm0, xmm1, xmm2, xmm3\n"
     "vpcmov xmm0, xmm1, [rax], xmm3\n"
     "vpcmov xmm0, xmm1, xmm2, [rax]\n"
     "vpcmov ymm0, ymm1, ymm2, ymm3\n"
     "vpperm xmm0, xmm1, xmm2, xmm3\n"
     "vpperm xmm0, xmm1, [rax], xmm3\n"
     "vpmacssww xmm0, xmm1, xmm2, xmm3\n"
     "vpmacssdqh xmm0, xmm1, [rax], xmm3\n"
     "vpmadcswd xmm0, xmm1, xmm2, xmm3\n",
     NULL},
    /* TC-215 / ADR-0157：TBM bextr（XOP M10 + imm32）整段往返。 */
    {64,
     "bextr eax, ebx, 0x12345678\n"
     "bextr rax, rbx, 0x12345678\n"
     "bextr eax, dword [rbx], 0x12345678\n"
     "bextr rax, qword [rbx], 0x12345678\n"
     "bextr r8, r9, 0x12345678\n",
     NULL},
    /* TC-208 / ADR-0151：x87 零操作数隐式形式整段往返；反汇编文本改用
     * 零操作数写法，重编字节必须与 NASM 3.02 相同。 */
    {64,
     "fadd\n"
     "fmul\n"
     "fsub\n"
     "fsubr\n"
     "fdiv\n"
     "fdivr\n"
     "fld\n"
     "fst\n"
     "fstp\n"
     "ffree\n"
     "fcomi\n"
     "fcomip\n"
     "fucomi\n"
     "fucomip\n"
     "fcmovb\n"
     "fcmove\n"
     "fcmovbe\n"
     "fcmovu\n"
     "fcmovnb\n"
     "fcmovne\n"
     "fcmovnbe\n"
     "fcmovnu\n",
     NULL},
    /* TC-229 / ADR-0169：三条新指令整段往返；vbitrev 由 avx512bmm 放行。 */
    {64,
     "urdmsr rax, rbx\n"
     "urdmsr rbx, rax\n"
     "uwrmsr rax, rbx\n"
     "uwrmsr rbx, rax\n",
     NULL},
    {64,
     "cpu avx512bmm\n"
     "vbitrev xmm0, xmm1\n"
     "vbitrev ymm0, ymm1\n"
     "vbitrev zmm0, zmm1\n",
     "cpu avx512bmm\n"},
    /* TC-230 / ADR-0170：四条 map4 指令整段往返，显式开 apx 门控。 */
    {64,
     "cpu apx\n"
     "push2 rax, rbx\n"
     "push2 rbx, rax\n"
     "push2p rax, rbx\n"
     "pop2 rax, rbx\n"
     "pop2p rax, rbx\n",
     "cpu apx\n"},
    /* TC-231 / ADR-0171：REX2 两条整段往返。 */
    {64,
     "cpu apx\n"
     "pushp rax\n"
     "pushp rbx\n"
     "pushp r8\n"
     "pushp r15\n"
     "popp rax\n"
     "popp r15\n",
     "cpu apx\n"},
    /* TC-233 / ADR-0173：r16 目的的整段往返。`movsx ax, bx` 带 66，
     * `movsx eax, bx` 不带——两条必须各自回到原字节。 */
    {64,
     "movsx ax, bx\n"
     "movsx eax, bx\n"
     "movzx ax, bx\n"
     "movzx eax, bx\n"
     "movsx ax, bl\n"
     "movsx ax, word [rbx]\n"
     "movsx r8w, r9w\n",
     NULL},
    /* TC-232 / ADR-0172：EGPR 两路整段往返。 */
    {64,
     "cpu apx\n"
     "push2 r16, r17\n"
     "push2 r31, r31\n"
     "push2 rax, r16\n"
     "push2p r16, r17\n"
     "pop2 r16, r17\n"
     "pop2p r16, r17\n"
     "pushp r16\n"
     "pushp r31\n"
     "popp r16\n"
     "popp r31\n",
     "cpu apx\n"},
    /* TC-239 / ADR-0177：REX2 通用形式整段往返。反汇编文本自带
     * `{rex2}`，重编必须回到同一批 D5 payload。 */
    {64,
     "cpu apx\n"
     "add {rex2} rax, rbx\n"
     "add rax, r16\n"
     "add r16, rax\n"
     "add r16, r17\n"
     "add {rex2} ax, bx\n"
     "add {rex2} al, bl\n"
     "add {rex2} eax, ebx\n"
     "add {rex2} rax, 1\n"
     "add {rex2} qword [rax], rbx\n"
     "add {rex2} rax, [rbx]\n"
     "add {rex2} qword [rax], 1\n"
     "add {rex2} rax, 0x1234\n"
     "add {rex2} rcx, 0x7f\n"
     "add {rex2} rcx, 0x80\n"
     "add {rex2} rax, [rbx+8]\n"
     "add {rex2} spl, bpl\n",
     "cpu apx\n"},
    /* TC-240 / ADR-0178：arith 其余成员的 EVEX/REX2 整段往返。 */
    {64,
     "cpu apx\n"
     "or {evex} rax, rbx\n"
     "and {nf} rax, rbx\n"
     "sub {evex} rax, 1\n"
     "xor rax, rbx, rcx\n"
     "adc {evex} rax, 0x1234\n"
     "sbb {evex} qword [rax], rbx\n"
     "or {rex2} rax, rbx\n"
     "and {rex2} qword [rax], rbx\n"
     "sub {rex2} rcx, 0x80\n"
     "xor rax, r16\n"
     "adc {rex2} ax, bx\n"
     "sbb {rex2} spl, bpl\n"
     "cmp {rex2} rax, rbx\n",
     "cpu apx\n"},
    /* TC-241 / ADR-0179：一元与移位的 EVEX 整段往返。 */
    {64,
     "cpu apx\n"
     "inc {evex} rax\n"
     "inc {nf} byte [rax]\n"
     "dec {evex} al\n"
     "neg {evex} qword [rax]\n"
     "neg {nf} rax\n"
     "not {evex} rax\n"
     "shl {evex} rax, 1\n"
     "shl {nf} rax, 1\n"
     "shl {evex} rax, cl\n"
     "shl {nf} eax, cl\n"
     "shl {evex} qword [rax], 1\n"
     "shr {evex} rax, cl\n"
     "sar {nf} al, 1\n"
     "rol {evex} rax, 0x7f\n"
     "ror {evex} rax, cl\n"
     "rcl {evex} ax, 1\n"
     "rcr {evex} rax, cl\n"
     "sal {evex} r16, 1\n",
     "cpu apx\n"},
    /* TC-242 / ADR-0180：mov/jmp/call 的 REX2 整段往返（含 idz 的
     * 0xffffffff 与 movabs 形状）。 */
    {64,
     "cpu apx\n"
     "mov {rex2} rax, rbx\n"
     "mov r16, rax\n"
     "mov rax, r16\n"
     "mov {rex2} r8b, r9b\n"
     "mov r16, [rbx]\n"
     "mov {rex2} rax, [rbx+0x1000]\n"
     "mov {rex2} al, 1\n"
     "mov r16, 1\n"
     "mov r16, 0xffffffff\n"
     "mov {rex2} rax, -1\n"
     "mov {rex2} rax, 0x1122334455667788\n"
     "mov {rex2} qword [rax], 1\n"
     "jmp {rex2} rax\n"
     "jmp r16\n"
     "call {rex2} rax\n"
     "call r16\n",
     "cpu apx\n"},
    /* TC-243 / ADR-0181：传统 push/pop 的 REX2 整段往返（含 D16 与内存）。 */
    {64,
     "cpu apx\n"
     "push {rex2} rax\n"
     "push r16\n"
     "push {rex2} ax\n"
     "push {rex2} r8\n"
     "push {rex2} qword [rax]\n"
     "push {rex2} word [rax]\n"
     "pop {rex2} rax\n"
     "pop r16\n"
     "pop {rex2} ax\n"
     "pop {rex2} qword [rax]\n"
     "pop {rex2} word [rax]\n",
     "cpu apx\n"},
    /* TC-244 / ADR-0182：M0=1 与同族 REX2 的整段往返。 */
    {64,
     "cpu apx\n"
     "test {rex2} rax, rbx\n"
     "test rax, r16\n"
     "test {rex2} rax, 1\n"
     "test {rex2} qword [rax], 1\n"
     "imul {rex2} rax, rbx\n"
     "imul rax, r16\n"
     "imul {rex2} rax\n"
     "imul {rex2} r16, 0x1234\n"
     "mul {rex2} rax\n"
     "mul r16\n"
     "div {rex2} r16\n"
     "idiv {rex2} r16\n"
     "mov {rex2} cr0, rax\n"
     "mov cr0, r16\n"
     "mov {rex2} rax, cr0\n"
     "mov {rex2} dr0, rax\n",
     "cpu apx\n"},
    /* TC-245 / ADR-0183：一元与移位的 REX2 整段往返（隐式 1 与 imm8）。 */
    {64,
     "cpu apx\n"
     "inc {rex2} rax\n"
     "inc {rex2} ax\n"
     "inc {rex2} al\n"
     "inc r16\n"
     "dec {rex2} eax\n"
     "neg {rex2} rax\n"
     "neg r16\n"
     "not {rex2} rax\n"
     "not r16\n"
     "shl {rex2} rax, cl\n"
     "shl {rex2} rax, 1\n"
     "shl {rex2} rax, 2\n"
     "shl r16, 1\n"
     "shr {rex2} word [rax], 1\n"
     "sar {rex2} dword [rax], cl\n"
     "sal r16, 2\n"
     "rol {rex2} eax, 2\n"
     "ror {rex2} al, 3\n"
     "ror r16, cl\n"
     "rcl {rex2} rax, 1\n"
     "rcr {rex2} ax, cl\n"
     "rcl r16, 3\n"
     "rcr r16, cl\n"
     "rcl {rex2} qword [rax+8], 1\n"
     "inc {rex2} byte [rsp]\n"
     "dec {rex2} word [r12]\n",
     "cpu apx\n"},
    /* TC-246 / ADR-0184：EGPR 内存基址/变址与 push 立即数整段往返。 */
    {64,
     "cpu apx\n"
     "mov rax, [r16]\n"
     "mov rax, [r20]\n"
     "mov rax, [r21]\n"
     "mov rax, [r16+r17*2]\n"
     "mov rax, [r16+r20*2]\n"
     "mov rax, [rbx+r16*2]\n"
     "mov rax, [r16+r21*4+0x1234]\n"
     "mov [r16], rax\n"
     "mov qword [r16], 1\n"
     "inc qword [r16]\n"
     "shl qword [r16], 1\n"
     "push qword [r16]\n"
     "pop qword [r16]\n"
     "imul rax, [r16]\n"
     "test [r16], rax\n"
     "mov rax, [r16*2]\n"
     "mov rax, [r16*4]\n"
     "mov rax, [r31]\n"
     "push {rex2} 1\n"
     "push {rex2} 0x80\n"
     "push {rex2} 0xffffffff\n",
     "cpu apx\n"},
    /* TC-247 / ADR-0185：lea 与 shld/shrd/bt 族的 REX2 整段往返。 */
    {64,
     "cpu apx\n"
     "lea {rex2} rax, [rbx]\n"
     "lea rax, [r16]\n"
     "lea rax, [r16+r17*2+8]\n"
     "lea r16, [r31]\n"
     "lea r31, [r16]\n"
     "lea ax, [r16]\n"
     "bt {rex2} rax, rbx\n"
     "bt rax, r16\n"
     "bt r16, rax\n"
     "bt r16, 3\n"
     "bt qword [r16], 3\n"
     "bt qword [rax], r16\n"
     "bts qword [rbx+r16*2], r16\n"
     "btr r16, r16\n"
     "btc qword [r16], r16\n"
     "shld {rex2} rax, rbx, cl\n"
     "shld rax, r16, cl\n"
     "shld qword [r16], rax, 3\n"
     "shld ax, bx, 3\n"
     "shrd {rex2} rax, rbx, 3\n"
     "shrd qword [rax], r16, cl\n"
     "shrd r16, rax, cl\n",
     "cpu apx\n"},
    /* TC-248 / ADR-0186：段寄存器 push/pop 的 REX2 整段往返。 */
    {64,
     "cpu apx\n"
     "push {rex2} fs\n"
     "pop {rex2} fs\n"
     "push {rex2} gs\n"
     "pop {rex2} gs\n",
     "cpu apx\n"},
    /* TC-249 / ADR-0187：32 位 EGPR 地址的整段往返。 */
    {64,
     "cpu apx\n"
     "mov eax, [r16d]\n"
     "mov rax, [r16d+8]\n"
     "mov eax, [r16d+r17d*2]\n"
     "mov eax, [r16d*4]\n"
     "mov [r16d], eax\n"
     "lea r16d, [r16d]\n"
     "mov r16d, eax\n",
     "cpu apx\n"},
    /* TC-250 / ADR-0188：8/16 位 EGPR 的整段往返。 */
    {64,
     "cpu apx\n"
     "mov r16w, ax\n"
     "mov ax, r16w\n"
     "mov r16w, 1\n"
     "mov r16b, al\n"
     "mov al, r16b\n"
     "mov r16b, 1\n"
     "add r16w, ax\n"
     "add r16b, al\n"
     "inc r16w\n"
     "mov [rax], r16w\n"
     "mov r16b, [rax]\n"
     "mov r16w, [r16d+4]\n"
     "mov r16b, spl\n"
     "lea r16w, [rax]\n"
     "bt r16w, ax\n"
     "push r16w\n"
     "pop r16w\n",
     "cpu apx\n"},
    /* TC-259 / ADR-0196：APX ccmp/ctest（map4 SCC）整段往返。 */
    {64,
     "cpu apx\n"
     "ccmpnz {dfv=} rax, rbx\n"
     "ccmpnz {dfv=cf} rax, rbx\n"
     "ccmpnz {dfv=of,sf,cf,zf} rax, rbx\n"
     "ccmpe {dfv=zf} [rbx], rax\n"
     "ccmpb {dfv=} byte [rbx], al\n"
     "ccmpg {dfv=} r16, r31\n"
     "ccmpg {dfv=} r16d, r17d\n"
     "ccmpg {dfv=} word [rbx], 0x1234\n"
     "ccmpg {dfv=} dword [rbx], 0x7f\n"
     "ccmpl {dfv=of,cf} rax, 0x1234\n"
     "ctestnz {dfv=} rax, rbx\n"
     "ctestnz {dfv=cf} [rbx], al\n"
     "ctestz {dfv=} rax, 0x1234\n"
     "ctestl {dfv=} byte [rbx], 0x7f\n"
     "ctestl {dfv=} word [rbx], 0x1234\n"
     "ccmpt {dfv=} rax, rbx\n"
     "ccmp 0, rax, rbx\n"
     "ctestg {dfv=} rax, 0x12345678\n",
     "cpu apx\n"},
};

/* 单条：解码文本 + 往返。 */
static void check_one(const DecCase *c) {
    unsigned char body[HEX_MAX];
    int           n = parse_hex(c->hex, body, sizeof body);
    CHECK(n > 0);
    if (n <= 0) {
        return;
    }

    LangDisasmInsn ins;
    int            len = lang_disasm_one(body, (size_t)n, c->bits, 0, &ins);
    CHECK_I64(len, n);
    if (len != n) {
        fprintf(stderr, "  bytes: %s (%d bits)\n", c->hex, c->bits);
        return;
    }
    CHECK_STR(ins.text, c->text);
    if (c->no_rt) {
        return;
    }
    CHECK_I64(ins.rip_rel, 0);

    /* 往返：把反解出的文本重新汇编，字节必须一字不差。用 ins.text 而不是
     * 表里的期望值——只有前者能证明「反汇编器的输出」是可重编的。 */
    char src[SRC_MAX];
    snprintf(src, sizeof src, "bits %d\n%s\n", c->bits, ins.text);
    unsigned char back[HEX_MAX];
    size_t        back_n = 0;
    if (!assemble(src, back, sizeof back, &back_n)) {
        g_checks++;
        g_failures++;
        fprintf(stderr, "FAIL %s:%d: cannot reassemble \"%s\"\n", __FILE__,
                __LINE__, ins.text);
        return;
    }
    CHECK_I64((long long)back_n, (long long)n);
    CHECK(back_n == (size_t)n && memcmp(back, body, (size_t)n) == 0);
    if (!(back_n == (size_t)n && memcmp(back, body, (size_t)n) == 0)) {
        fprintf(stderr, "  rt mismatch: %s (%d bits) -> \"%s\" -> %zu bytes\n",
                c->hex, c->bits, ins.text, back_n);
    }
}

/* 整段：装配 → 逐条反汇编 → 整段再装配 → 字节比较。 */
static void check_roundtrip(const RtCase *c) {
    char src[SRC_MAX];
    snprintf(src, sizeof src, "bits %d\n%s", c->bits, c->src);

    unsigned char body[SRC_MAX];
    size_t        n = 0;
    CHECK(assemble(src, body, sizeof body, &n));
    if (n == 0) {
        return;
    }

    char   text[SRC_MAX * 2];
    size_t at = 0;
    text[0] = '\0';
    size_t   off = 0;
    uint64_t addr = 0;
    while (off < n) {
        LangDisasmInsn ins;
        int len = lang_disasm_one(body + off, n - off, c->bits, addr, &ins);
        CHECK(len > 0);
        if (len <= 0) {
            return;
        }
        CHECK_I64(ins.rip_rel, 0);
        int w = snprintf(text + at, sizeof text - at, "%s\n", ins.text);
        CHECK(w > 0 && at + (size_t)w < sizeof text);
        if (w <= 0) {
            return;
        }
        at += (size_t)w;
        off += (size_t)len;
        addr += (uint64_t)len;
    }

    char src2[SRC_MAX * 3];
    int  w2 = snprintf(src2, sizeof src2, "bits %d\n%s%s", c->bits,
                       c->reasm_prefix ? c->reasm_prefix : "", text);
    CHECK(w2 > 0 && (size_t)w2 < sizeof src2);
    unsigned char back[SRC_MAX];
    size_t        back_n = 0;
    CHECK(assemble(src2, back, sizeof back, &back_n));
    CHECK_I64((long long)back_n, (long long)n);
    CHECK(back_n == n && memcmp(back, body, n) == 0);
    if (!(back_n == n && memcmp(back, body, n) == 0)) {
        fprintf(stderr, "  rt mismatch for bits %d\n--- src:\n%s--- disasm:\n%s",
                c->bits, c->src, text);
    }
}

/* 64 位 RIP 相对：源语言里没有对应写法（`rip` 不是寄存器），只能标出
 * 来让上层知道这条不满足往返判据。 */
static void check_rip_rel(void) {
    unsigned char body[16];
    int           n = parse_hex("03 05 34 12 00 00", body, sizeof body);
    CHECK(n > 0);
    LangDisasmInsn ins;
    int            len = lang_disasm_one(body, (size_t)n, 64, 0, &ins);
    CHECK_I64(len, n);
    CHECK_I64(ins.rip_rel, 1);
    CHECK_STR(ins.text, "add eax, dword [0x1234]");

    /* 同样的字节在 32 位模式是绝对寻址（SIB 无基址），不是 rip 相对。 */
    len = lang_disasm_one(body, (size_t)n, 32, 0, &ins);
    CHECK_I64(len, n);
    CHECK_I64(ins.rip_rel, 0);
}

/* 未识别原因（ADR-0058 D1/D2）：四类分开上报，且与 known 必须自洽。
 *
 * 期望值来源：`lang_disasm.c` 的四条返回路径——
 *   D6       没有任何形式匹配        → UNKNOWN
 *   B8 01 00 读 imm32 撞上输入末尾    → TRUNCATED（曾报成 UNKNOWN）
 *   66 67    只有前缀没有操作码       → PREFIX_ONLY
 *   8C 00    解码成功但汇编不回原字节 → UNENCODABLE（BUG-023 / TC-068 那条） */
static void check_reason(const char *hex, int want_known, int want_reason) {
    unsigned char body[HEX_MAX];
    int           n = parse_hex(hex, body, sizeof body);
    CHECK(n > 0);
    if (n <= 0) {
        return;
    }
    LangDisasmInsn ins;
    int            len = lang_disasm_one(body, (size_t)n, 32, 0, &ins);
    CHECK(len > 0);
    CHECK_I64(ins.known, want_known);
    CHECK_I64(ins.reason, want_reason);
    /* known 与 reason 不能各说各话。 */
    CHECK((ins.known == 1) == (ins.reason == LANG_DISASM_OK));
}

static void check_reasons(void) {
    check_reason("82", 0, LANG_DISASM_UNKNOWN);
    check_reason("B8 01 00", 0, LANG_DISASM_TRUNCATED);
    check_reason("0F", 0, LANG_DISASM_TRUNCATED);
    check_reason("66 67", 0, LANG_DISASM_PREFIX_ONLY);
    check_reason("8C 00", 0, LANG_DISASM_UNENCODABLE);
    check_reason("90", 1, LANG_DISASM_OK);
}

/* 输出行的版式（ADR-0066 / TC-098）：`lang_disasm_print_row()` 换成手写
 * 拼接 + 单次 `fwrite` 之后，**字节序列必须与旧 `fprintf` 版式逐字节一致**。
 *
 * 这里的期望值由 `snprintf` 独立重建（走的是旧实现那条路径），不是拿被测
 * 实现自证；重点是**行长度没有上限**——`db` 退化行在前缀密集时会把整段
 * 输入并成一行，缓冲必须按块刷出（TC-098 第一版按 15 字节定长，实测在
 * 16 MiB 的 `prefix-dense` 上直接踩栈 `0xC0000409`）。 */

/* 独立重建一整行（旧 `fprintf` 版式的等价物）。 */
static size_t expect_row(char *dst, int digits, uint64_t addr,
                         const unsigned char *bytes, int len,
                         const char *text, bool rip_rel) {
    size_t p = 0;
    p += (size_t)snprintf(dst + p, 32, "%0*llx", digits,
                          (unsigned long long)addr);
    p += (size_t)snprintf(dst + p, 8, "  ");
    int shown = len < 8 ? len : 8;
    for (int k = 0; k < shown; k++) {
        p += (size_t)snprintf(dst + p, 8, k ? " %02X" : "%02X",
                              (unsigned)bytes[k]);
    }
    for (int col = shown > 0 ? shown * 3 - 1 : 0; col < 23; col++) {
        dst[p++] = ' ';
    }
    if (len > 8) {
        dst[p++] = ' ';
        for (int k = 8; k < len; k++) {
            p += (size_t)snprintf(dst + p, 8, " %02X", (unsigned)bytes[k]);
        }
    }
    dst[p++] = ' ';
    dst[p++] = ' ';
    p += (size_t)snprintf(dst + p, 256, "%s", text);
    if (rip_rel) {
        p += (size_t)snprintf(dst + p, 32, "  ; rip-rel");
    }
    dst[p++] = '\n';
    dst[p] = '\0';
    return p;
}

/* 跑一次渲染并读回文本。 */
static size_t render_row(char *out, size_t cap, int digits, uint64_t addr,
                         const unsigned char *bytes, int len,
                         const char *text, bool rip_rel) {
    LangDisasmInsn ins;
    FILE          *f;
    size_t         n;

    memset(&ins, 0, sizeof ins);
    (void)snprintf(ins.text, sizeof ins.text, "%s", text);
    ins.rip_rel = rip_rel;
    f = tmpfile();
    if (!f) {
        return 0;
    }
    lang_disasm_print_row(f, digits, addr, bytes, len, &ins);
    rewind(f);
    n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
    return n;
}

/* 同一条行分别走「快路径」与「带角色的渲染」：后者的 enabled 传 0，
 * 输出必须与 print_row 逐字节相同（ADR-0103 D5 的一致性判据）。
 * 版式在两边各写一次，靠这条断言防漂移。 */
static size_t render_row_themed(char *out, size_t cap, int digits,
                                uint64_t addr, const unsigned char *bytes,
                                int len, const char *text, bool rip_rel) {
    LangDisasmInsn ins;
    FILE          *f;
    size_t         n;

    memset(&ins, 0, sizeof ins);
    (void)snprintf(ins.text, sizeof ins.text, "%s", text);
    ins.rip_rel = rip_rel;
    f = tmpfile();
    if (!f) {
        return 0;
    }
    lang_disasm_print_row_themed(f, NULL, 0, digits, addr, bytes, len, &ins);
    rewind(f);
    n = fread(out, 1, cap - 1, f);
    out[n] = '\0';
    fclose(f);
    return n;
}

static void check_row_consistency(const char *what, int digits, uint64_t addr,
                                  const unsigned char *bytes, int len,
                                  const char *text, bool rip_rel) {
    static char plain[8192];
    static char themed[8192];
    size_t      np = render_row(plain, sizeof plain, digits, addr, bytes, len,
                                text, rip_rel);
    size_t      nt = render_row_themed(themed, sizeof themed, digits, addr,
                                       bytes, len, text, rip_rel);

    (void)what;
    CHECK_I64((long long)nt, (long long)np);
    CHECK_STR(themed, plain);
}

static void check_one_row(const char *what, int digits, uint64_t addr,
                          const unsigned char *bytes, int len,
                          const char *text, bool rip_rel) {
    static char got[8192];
    static char want[8192];
    size_t      w = expect_row(want, digits, addr, bytes, len, text, rip_rel);
    size_t      g;

    (void)what;
    g = render_row(got, sizeof got, digits, addr, bytes, len, text, rip_rel);
    CHECK_I64((long long)g, (long long)w);
    CHECK_STR(got, want);
}

static void check_print_row(void) {
    /* ① 1 字节、文本短：字节列补齐到 23 列。 */
    {
        static const unsigned char b[] = {0x90};
        check_one_row("short", 4, 0x100u, b, 1, "nop", false);
    }
    /* ② 15 字节（x86 单条上限）、rip-rel 后缀、地址大写字母区分：
     *    地址必须小写、字节列必须大写。 */
    {
        static const unsigned char b[] = {0x48, 0x8B, 0x05, 0xAB, 0xCD,
                                          0xEF, 0x01, 0x00, 0x90, 0x90,
                                          0x90, 0x90, 0x90, 0x90, 0x90};
        check_one_row("max-len", 16, 0x7FFF0000DEADBEEFull, b, 15,
                      "mov rax, [rip+0x1EFCDAB]", true);
    }
    /* ③ 10 字节（MOFFS）：第 9 个字节起单空格续接，与 8 字节列同版式。 */
    {
        static const unsigned char b[] = {0x66, 0x67, 0xF2, 0x0F, 0x1E,
                                          0xFA, 0x90, 0x90, 0x90, 0x90};
        check_one_row("tail", 8, 0x10u, b, 10, "db 0x66", false);
    }
    /* ④ 超长行：`db` 退化成整段一行（16 MiB 的 prefix-dense 就是这样）。
     *    这里用 300 字节跨过缓冲边界，验证按块刷出的字节序列不变。 */
    {
        static unsigned char b[300];
        for (int k = 0; k < 300; k++) {
            b[k] = (unsigned char)(0x66 + (k & 3));
        }
        check_one_row("chunked", 16, 0u, b, 300, "db 0x66, ...", false);
    }
    /* ⑤ 文本 191 字符（`text` 上限）：不许被"留位"逻辑截断。 */
    {
        static const unsigned char b[] = {0xC3};
        static char                text[200];
        for (int k = 0; k < 191; k++) {
            text[k] = (char)('a' + k % 26);
        }
        text[191] = '\0';
        check_one_row("long-text", 4, 0xFFFEu, b, 1, text, false);
    }

    /* 带角色渲染（enabled = 0）与快路径必须逐字节一致：覆盖短行、
     * 15 字节上限、MOFFS 尾巴、超长分块行与 rip-rel 后缀。 */
    {
        static const unsigned char b1[] = {0x90};
        check_row_consistency("short", 4, 0x100u, b1, 1, "nop", false);
    }
    {
        static const unsigned char b2[] = {0x48, 0x8B, 0x05, 0xAB, 0xCD,
                                           0xEF, 0x01, 0x00, 0x90, 0x90,
                                           0x90, 0x90, 0x90, 0x90, 0x90};
        check_row_consistency("max-len", 16, 0x7FFF0000DEADBEEFull, b2, 15,
                              "mov rax, [rip+0x1EFCDAB]", true);
    }
    {
        static const unsigned char b3[] = {0x66, 0x67, 0xF2, 0x0F, 0x1E,
                                           0xFA, 0x90, 0x90, 0x90, 0x90};
        check_row_consistency("tail", 8, 0x10u, b3, 10, "db 0x66", false);
    }
    {
        static unsigned char b4[300];
        for (int k = 0; k < 300; k++) {
            b4[k] = (unsigned char)(0x66 + (k & 3));
        }
        check_row_consistency("chunked", 16, 0u, b4, 300, "db 0x66, ...",
                              false);
    }
    {
        static const unsigned char b5[] = {0xC3};
        static char                text[200];
        for (int k = 0; k < 191; k++) {
            text[k] = (char)('a' + k % 26);
        }
        text[191] = '\0';
        check_row_consistency("long-text", 4, 0xFFFEu, b5, 1, text, false);
    }
}

/* TC-259 / ADR-0196：SCC 的已知边界。`ctest /1`（F7 /1）在 XED 里没有
 * 定义，NASM 也默认选 /0；解码保持 db，不伪造往返。 */
static void check_scc_boundaries(void) {
    unsigned char body[HEX_MAX];
    int           n = parse_hex("62 F4 84 0C F7 C8 34 12", body, sizeof body);
    CHECK(n > 0);
    if (n <= 0) {
        return;
    }
    LangDisasmInsn ins;
    int            len = lang_disasm_one(body, (size_t)n, 64, 0, &ins);
    CHECK_I64(len, 5);
    CHECK_I64(ins.known, 0);
    CHECK_STR(ins.text, "db 0x62, 0xF4, 0x84, 0x0C, 0xF7");
}

/* TC-477 / ADR-0284 D2: encoding anatomy byte spans from the single decoder.
 * Expected spans are hand-derived from SDM Vol.2 byte layouts (legacy
 * prefix, REX/REX2/VEX/EVEX/XOP, opcode map escape bytes, ModRM, SIB, disp,
 * trailing immediate). */
typedef struct {
    int kind;
    int off;
    int len;
} AnatExpect;

static void check_anatomy_case(int bits, const char *hex, const AnatExpect *want, int n_want) {
    unsigned char body[HEX_MAX];
    int           n = parse_hex(hex, body, sizeof body);
    CHECK(n > 0);
    if (n <= 0) {
        return;
    }

    LangDisasmInsn  plain;
    LangDisasmInsn  ins;
    LangDisasmAnat  an;
    memset(&plain, 0, sizeof plain);
    memset(&ins, 0, sizeof ins);
    memset(&an, 0, sizeof an);
    int plain_len = lang_disasm_one(body, (size_t)n, bits, 0, &plain);
    int len = lang_disasm_one_anatomy(body, (size_t)n, bits, 0, &ins, &an);
    CHECK_I64(len, plain_len);
    CHECK_I64(len, n);
    CHECK_STR(ins.text, plain.text);
    CHECK_I64(ins.known, plain.known);
    CHECK_I64(ins.reason, plain.reason);
    CHECK_I64(ins.rip_rel, plain.rip_rel);
    CHECK_I64(ins.known, 1);
    CHECK_I64(ins.reason, LANG_DISASM_OK);
    CHECK_I64(an.n_fields, n_want);

    int expect_off = 0;
    int seen[LANG_DISASM_ANAT_IMM + 1];
    memset(seen, 0, sizeof seen);
    for (int i = 0; i < an.n_fields && i < n_want; i++) {
        CHECK_I64(an.fields[i].kind, want[i].kind);
        CHECK_I64(an.fields[i].offset, want[i].off);
        CHECK_I64(an.fields[i].len, want[i].len);
        CHECK_I64(an.fields[i].offset, expect_off);
        CHECK(an.fields[i].len > 0);
        if (an.fields[i].kind >= 1 && an.fields[i].kind <= LANG_DISASM_ANAT_IMM) {
            CHECK_I64(seen[an.fields[i].kind], 0);
            seen[an.fields[i].kind] = 1;
        }
        expect_off += an.fields[i].len;
    }
    CHECK_I64(expect_off, len);
}

static void check_anatomy_invalid(const char *hex, int bits, int want_reason) {
    unsigned char body[HEX_MAX];
    int           n = parse_hex(hex, body, sizeof body);
    CHECK(n > 0);
    if (n <= 0) {
        return;
    }
    LangDisasmInsn plain;
    LangDisasmInsn ins;
    LangDisasmAnat an;
    memset(&plain, 0, sizeof plain);
    memset(&ins, 0, sizeof ins);
    memset(&an, 0, sizeof an);
    int plain_len = lang_disasm_one(body, (size_t)n, bits, 0, &plain);
    int len = lang_disasm_one_anatomy(body, (size_t)n, bits, 0, &ins, &an);
    CHECK_I64(len, plain_len);
    CHECK_STR(ins.text, plain.text);
    CHECK_I64(ins.known, plain.known);
    CHECK_I64(ins.reason, plain.reason);
    CHECK_I64(ins.known, 0);
    CHECK_I64(ins.reason, want_reason);
    CHECK_I64(an.n_fields, 0);
}

static void check_anatomy(void) {
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_LEGACY_PREFIX, 0, 1},
            {LANG_DISASM_ANAT_OPCODE, 1, 2},
            {LANG_DISASM_ANAT_MODRM, 3, 1},
            {LANG_DISASM_ANAT_SIB, 4, 1},
            {LANG_DISASM_ANAT_DISP, 5, 1},
        };
        check_anatomy_case(64, "F3 0F 10 44 8D 04", w, 5);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_REX, 0, 1},
            {LANG_DISASM_ANAT_OPCODE, 1, 1},
            {LANG_DISASM_ANAT_MODRM, 2, 1},
            {LANG_DISASM_ANAT_DISP, 3, 4},
        };
        check_anatomy_case(64, "48 8B 05 10 00 00 00", w, 4);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_VEX, 0, 2},
            {LANG_DISASM_ANAT_OPCODE, 2, 1},
            {LANG_DISASM_ANAT_MODRM, 3, 1},
        };
        check_anatomy_case(64, "C5 F8 58 C1", w, 3);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_EVEX, 0, 4},
            {LANG_DISASM_ANAT_OPCODE, 4, 1},
            {LANG_DISASM_ANAT_MODRM, 5, 1},
        };
        check_anatomy_case(64, "62 F1 7C 48 58 C1", w, 3);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_XOP, 0, 3},
            {LANG_DISASM_ANAT_OPCODE, 3, 1},
            {LANG_DISASM_ANAT_MODRM, 4, 1},
        };
        check_anatomy_case(64, "8F E9 78 01 CB", w, 3);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_REX2, 0, 2},
            {LANG_DISASM_ANAT_OPCODE, 2, 1},
        };
        check_anatomy_case(64, "D5 18 50", w, 2);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_REX2, 0, 2},
            {LANG_DISASM_ANAT_OPCODE, 2, 1},
            {LANG_DISASM_ANAT_MODRM, 3, 1},
        };
        check_anatomy_case(64, "D5 80 22 C0", w, 3);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_OPCODE, 0, 3},
            {LANG_DISASM_ANAT_MODRM, 3, 1},
        };
        check_anatomy_case(64, "0F 38 F0 00", w, 2);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_LEGACY_PREFIX, 0, 1},
            {LANG_DISASM_ANAT_OPCODE, 1, 3},
            {LANG_DISASM_ANAT_MODRM, 4, 1},
            {LANG_DISASM_ANAT_IMM, 5, 1},
        };
        check_anatomy_case(64, "66 0F 3A 14 00 02", w, 4);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_OPCODE, 0, 2},
            {LANG_DISASM_ANAT_MODRM, 2, 1},
            {LANG_DISASM_ANAT_IMM, 3, 1},
        };
        check_anatomy_case(64, "0F 0F C1 9E", w, 3);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_VEX, 0, 3},
            {LANG_DISASM_ANAT_OPCODE, 3, 1},
            {LANG_DISASM_ANAT_MODRM, 4, 1},
            {LANG_DISASM_ANAT_IMM, 5, 1},
        };
        check_anatomy_case(64, "C4 E3 79 68 C1 20", w, 4);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_OPCODE, 0, 1},
            {LANG_DISASM_ANAT_IMM, 1, 3},
        };
        check_anatomy_case(16, "C8 10 00 00", w, 2);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_OPCODE, 0, 1},
            {LANG_DISASM_ANAT_IMM, 1, 4},
        };
        check_anatomy_case(32, "B8 78 56 34 12", w, 2);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_OPCODE, 0, 2},
            {LANG_DISASM_ANAT_MODRM, 2, 1},
        };
        check_anatomy_case(32, "0F B6 C0", w, 2);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_LEGACY_PREFIX, 0, 1},
            {LANG_DISASM_ANAT_OPCODE, 1, 1},
        };
        check_anatomy_case(64, "F3 90", w, 2);
    }
    {
        static const AnatExpect w[] = {
            {LANG_DISASM_ANAT_OPCODE, 0, 1},
            {LANG_DISASM_ANAT_MODRM, 1, 1},
        };
        check_anatomy_case(16, "DB 2F", w, 2);
    }

    check_anatomy_invalid("82", 32, LANG_DISASM_UNKNOWN);
    check_anatomy_invalid("B8 01 00", 32, LANG_DISASM_TRUNCATED);
    check_anatomy_invalid("66 67", 32, LANG_DISASM_PREFIX_ONLY);
    check_anatomy_invalid("8C 00", 32, LANG_DISASM_UNENCODABLE);

    /* Anatomy request must not alter lang_disasm_one output; invalid
     * arguments leave the anatomy empty. */
    {
        unsigned char body[2] = {0x90, 0x90};
        LangDisasmInsn ins;
        LangDisasmAnat an;
        memset(&an, 0, sizeof an);
        an.n_fields = 99;
        CHECK_I64(lang_disasm_one_anatomy(NULL, 1, 16, 0, &ins, &an), 0);
        CHECK_I64(an.n_fields, 0);
        CHECK_I64(lang_disasm_one_anatomy(body, 0, 16, 0, &ins, &an), 0);
        CHECK_I64(an.n_fields, 0);
    }
}

static void run_tests(void) {
    check_rip_rel();
    check_reasons();
    check_print_row();
    check_scc_boundaries();
    check_anatomy();
    for (size_t i = 0; i < sizeof DEC_CASES / sizeof DEC_CASES[0]; i++) {
        check_one(&DEC_CASES[i]);
    }
    for (size_t i = 0; i < sizeof RT_CASES / sizeof RT_CASES[0]; i++) {
        check_roundtrip(&RT_CASES[i]);
    }
}

TEST_MAIN()
