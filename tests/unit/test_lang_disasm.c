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

static void quiet_sink(void *user, int level, const char *file, int line,
                       int col, const char *message) {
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

    /* --- W 位与形式不符：不许硬认（vpermq 只有 W1、vpshufb 只有 W0） --- */
    {64, "C4 E3 7D 00", "db 0xC4, 0xE3, 0x7D, 0x00", false},
    {64, "C4 E2 E9 00", "db 0xC4, 0xE2, 0xE9, 0x00", false},

    /* --- 16/32 位下 C5/C4 是 LDS/LES，不是 VEX（Intel SDM） --- */
    {16, "C5 00", "lds ax, word [bx+si]", false},
    {16, "C4 00", "les ax, word [bx+si]", false},
    {32, "C5 00", "lds eax, dword [eax]", false},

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
    {16, "D6", "db 0xD6", false},
    {64, "62", "db 0x62", false},
};

/* 多语句往返：整段装配 → 整段反汇编 → 再装配，比单条更能抓到前缀/宽度
 * 状态串味（前一条的 66 漏到后一条之类）。 */
typedef struct {
    int         bits;
    const char *src;
} RtCase;

static const RtCase RT_CASES[] = {
    {16,
     "mov ax, 0x1234\n"
     "int 0x21\n"
     "nop\n"},
    {16,
     "add ax, word [bx+si+0x4]\n"
     "add ax, word [0x1234]\n"
     "mov al, [bx]\n"
     "mov [0x1234], ax\n"},
    {16,
     "l1: nop\n"
     "jmp l1\n"
     "jcxz l1\n"
     "loop l1\n"},
    {64,
     "mov rax, 1\n"
     "mov eax, 1\n"
     "ret\n"},
    {64,
     "addsd xmm0, xmm1\n"
     "addss xmm0, xmm1\n"
     "paddb xmm0, xmm1\n"
     "xorps xmm0, xmm1\n"},
    {64,
     "rep movsb\n"
     "movsq\n"
     "lock add dword [rcx], eax\n"},
    /* VEX 整段：L 与 pp 各自独立，前一条的宽度不能串到后一条。 */
    {64,
     "vaddps xmm1, xmm2, xmm3\n"
     "vaddps ymm1, ymm2, ymm3\n"
     "vmovdqa ymm0, ymm1\n"
     "vpsllw xmm1, xmm2, 3\n"
     "bextr eax, ecx, edx\n"},
    {64,
     "vmovss dword [rax], xmm1\n"
     "vaddps xmm1, xmm2, [rax+0x10]\n"
     "vaddps xmm1, xmm2, [rbx+rcx*4+0x1234]\n"
     "vzeroupper\n"},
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

    char src2[SRC_MAX * 2];
    snprintf(src2, sizeof src2, "bits %d\n%s", c->bits, text);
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

static void run_tests(void) {
    check_rip_rel();
    for (size_t i = 0; i < sizeof DEC_CASES / sizeof DEC_CASES[0]; i++) {
        check_one(&DEC_CASES[i]);
    }
    for (size_t i = 0; i < sizeof RT_CASES / sizeof RT_CASES[0]; i++) {
        check_roundtrip(&RT_CASES[i]);
    }
}

TEST_MAIN()
