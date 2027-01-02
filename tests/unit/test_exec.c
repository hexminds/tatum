/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* 16 位离线执行引擎的单测（ADR-0112 / TC-159）。
 *
 * 期望值出处：SDM Vol.2 各指令页的 Operation / Flags Affected 小节；
 * 操作码字节与 NASM 3.02 的汇编结果逐字节核对。每条标志断言旁写出推导式。
 * 失败路径必须证明 CPU 快照逐字段不变（设计文档 §5）。 */

#include "test.h"

#include "exec.h"
#include "lang_cpu_tables.h"

#include <string.h>

static uint8_t g_mem[EXEC_MEM_SIZE];
static uint8_t g_seg_mem[0x110000];
static ExecCpu g_cpu;

static void setup(uint16_t org, const uint8_t *code, size_t n) {
    memset(g_mem, 0, sizeof g_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    exec_init(&g_cpu, 16, org, g_mem);
    if (n) {
        exec_load_image(&g_cpu, code, n);
    }
}

static uint16_t fl(int bit) { return (uint16_t)(1u << bit); }

static void setup_bits(int bits, uint16_t org, const uint8_t *code, size_t n) {
    memset(g_mem, 0, sizeof g_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    exec_init(&g_cpu, bits, org, g_mem);
    if (n) {
        exec_load_image(&g_cpu, code, n);
    }
}

/* Non-wrapping flat memory setup for bounds and large-memory cases. */
static void setup_flat_mem(int bits, uint64_t org, uint8_t *mem, size_t mem_size,
                           const uint8_t *code, size_t n) {
    memset(mem, 0, mem_size);
    memset(&g_cpu, 0, sizeof g_cpu);
    CHECK(exec_init_mem(&g_cpu, bits, org, mem, mem_size));
    if (n) {
        exec_load_image(&g_cpu, code, n);
    }
}

/* --- 指令逐类 ---------------------------------------------------- */

static void nop_and_hlt(void) {
    static const uint8_t code[] = {0x90, 0xF4};
    setup(0x100, code, sizeof code);

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x101); /* NOP 90：IP 前进 1 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x102); /* HLT F4：停在 HLT 之后 */
    CHECK(g_cpu.halted);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_HALTED);
    CHECK_I64(g_cpu.ip, 0x102); /* 停机后不再取指 */
}

static void mov_immediates(void) {
    static const uint8_t code[] = {0xB8, 0x34, 0x12, /* mov ax,0x1234 */
                                   0xB4, 0x05};      /* mov ah,5 */
    setup(0x100, code, sizeof code);

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0x1234);
    CHECK_I64(g_cpu.ip, 0x103);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0x0534); /* AH=5 替换高字节，低字节 0x34 保留 */
    CHECK_I64(g_cpu.ip, 0x105);
}

static void mov_reg_mem_forms(void) {
    static const uint8_t code[] = {
        0xB8, 0x34, 0x12, /* mov ax,0x1234 */
        0xBB, 0x00, 0x20, /* mov bx,0x2000 */
        0x89, 0x07,       /* mov [bx],ax */
        0x8B, 0x07,       /* mov ax,[bx] */
        0xC6, 0x07, 0x7F, /* mov byte [bx],0x7f */
        0x8A, 0x07        /* mov al,[bx] */
    };
    setup(0x100, code, sizeof code);

    for (int i = 0; i < 4; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2000], 0x34);
    CHECK_I64(g_mem[0x2001], 0x12);
    CHECK_I64(g_cpu.gpr[0], 0x1234); /* [bx] 回读 */

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_mem[0x2000], 0x7F);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0x127F); /* AL 被内存字节替换，AH 不变 */
}

static void modrm_disp_and_base(void) {
    /* mov ax,0x1234; mov bx,0x2000; mov si,2;
     * mov [bx+si+0x10],ax (89 40 10); mov ax,[bx+si+0x10] (8B 40 10) */
    static const uint8_t code[] = {0xB8, 0x34, 0x12, 0xBB, 0x00, 0x20, 0xBE, 0x02,
                                   0x00, 0x89, 0x40, 0x10, 0x8B, 0x40, 0x10};
    setup(0x100, code, sizeof code);

    for (int i = 0; i < 4; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2012], 0x34); /* 0x2000 + SI 2 + disp8 0x10 */
    CHECK_I64(g_mem[0x2013], 0x12);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0x1234);
}

static void add_sub_cmp_flags(void) {
    /* mov ax,0xffff; add ax,1 → 0x0000
     * CF=1（0xffff+1 超出 16 位）；OF=0（有符号 -1+1=0 未溢出）；
     * ZF=1；PF=1（低字节 0 中 1 的个数 0 为偶数）；AF=1（0xf+1 半字节进位） */
    static const uint8_t code[] = {0xB8, 0xFF, 0xFF, 0x05, 0x01, 0x00, 0x2D, 0x01, 0x00};
    setup(0x100, code, sizeof code);

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0);
    CHECK((g_cpu.flags & fl(0)) != 0);  /* CF */
    CHECK((g_cpu.flags & fl(6)) != 0);  /* ZF */
    CHECK((g_cpu.flags & fl(2)) != 0);  /* PF */
    CHECK((g_cpu.flags & fl(4)) != 0);  /* AF */
    CHECK((g_cpu.flags & fl(11)) == 0); /* OF */

    /* sub ax,1 → 0xffff：0x0000-1 借位 CF=1；SF=1（最高位 1）；ZF=0 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0xFFFF);
    CHECK((g_cpu.flags & fl(0)) != 0);
    CHECK((g_cpu.flags & fl(7)) != 0);
    CHECK((g_cpu.flags & fl(6)) == 0);
}

static void cmp_does_not_write_register(void) {
    /* mov ax,5; mov bx,7; cmp ax,bx (39 d8)
     * 5-7 = 0xfffe：CF=1（无符号借位）、SF=1、ZF=0；AX 必须仍是 5 */
    static const uint8_t code[] = {0xB8, 0x05, 0x00, 0xBB, 0x07, 0x00, 0x39, 0xD8};
    setup(0x100, code, sizeof code);
    for (int i = 0; i < 3; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_cpu.gpr[0], 5);
    CHECK((g_cpu.flags & fl(0)) != 0);
    CHECK((g_cpu.flags & fl(7)) != 0);
}

static void inc_dec_preserve_cf(void) {
    /* mov ax,0xffff; add ax,1 → 0, CF=1; inc ax → 1 (ZF=0, CF 不变);
     * dec ax → 0 (ZF=1, SF=0, CF 仍为 1) */
    static const uint8_t code[] = {0xB8, 0xFF, 0xFF, 0x05, 0x01, 0x00, 0x40, 0x48};
    setup(0x100, code, sizeof code);
    for (int i = 0; i < 3; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_cpu.gpr[0], 1);
    CHECK((g_cpu.flags & fl(0)) != 0); /* INC 不改 CF */
    CHECK((g_cpu.flags & fl(6)) == 0);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0);
    CHECK((g_cpu.flags & fl(6)) != 0);
    CHECK((g_cpu.flags & fl(7)) == 0);
    CHECK((g_cpu.flags & fl(0)) != 0);
}

static void jumps(void) {
    /* EB FE：rel8 = -2，目标 = 0x102 + (-2) = 0x100（跳回自身） */
    static const uint8_t self_jmp[] = {0xEB, 0xFE};
    setup(0x100, self_jmp, sizeof self_jmp);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x100);

    /* mov ax,0; cmp ax,0; jz +2 → 跳过 2 字节；E9 相对 16 位 */
    static const uint8_t jcc[] = {0xB8, 0x00, 0x00, 0x3D, 0x00, 0x00,
                                  0x74, 0x02, 0x90, 0x90, 0xEB, 0x01};
    setup(0x100, jcc, sizeof jcc);
    for (int i = 0; i < 3; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_cpu.ip, 0x10A); /* JZ at 0x106: 0x108 + 2 = 0x10A */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x10D); /* EB 01 at 0x10A: 0x10C + 1 */
}

static void stack_call_ret(void) {
    /* mov ax,0x1234; push ax; pop bx; call +0 (跳到 RET); ret */
    static const uint8_t code[] = {0xB8, 0x34, 0x12, 0x50, 0x5B, 0xE8, 0x00, 0x00, 0xC3};
    setup(0x100, code, sizeof code);

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x104);
    CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC); /* SP 先减 2 */
    CHECK_I64(g_mem[0xFFFC], 0x34);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[3], 0x1234); /* BX */
    CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x108); /* CALL 0x105 + 3 + 0 */
    CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
    CHECK_I64(g_mem[0xFFFC], 0x08); /* 返回地址 0x108 小端 */
    CHECK_I64(g_mem[0xFFFD], 0x01);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* RET */
    CHECK_I64(g_cpu.ip, 0x108);
    CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
}

/* --- 失败路径 ---------------------------------------------------- */

static void failure_keeps_state(void) {
    static const uint8_t unknown[] = {0x0F, 0x04}; /* off-whitelist 0F opcode (ADR-0291 D6) */
    setup(0x100, unknown, sizeof unknown);
    g_cpu.gpr[0] = 0x1234;
    g_cpu.flags = fl(6);

    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

    static const uint8_t truncated[] = {0xEB}; /* Jcc/JMP 缺位移 */
    setup(0x100, truncated, sizeof truncated);
    before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

    static const uint8_t wide_unknown[] = {0xF1}; /* 32 位白名单外 */
    setup(0x100, wide_unknown, sizeof wide_unknown);
    g_cpu.bits = 32; /* TC-160 起 32 位可执行，但 F1 仍是白名单外 */
    before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
}

static void register_accessors(void) {
    setup(0x100, NULL, 0);
    CHECK(exec_reg_index("ax") == 0);
    CHECK(exec_reg_index("SP") == EXEC_SP);
    CHECK(exec_reg_index("flags") == 13);
    CHECK(exec_reg_index("nope") == -1);
    CHECK(exec_reg_is_high_byte("ah") == 1);
    CHECK(exec_reg_is_high_byte("al") == 0);

    exec_reg_set(&g_cpu, 0, 0, 0x1234);
    CHECK_I64(exec_reg_get(&g_cpu, 0, 0), 0x1234);
    exec_reg_set(&g_cpu, 0, 1, 0xAB);
    CHECK_I64(exec_reg_get(&g_cpu, 0, 0), 0xAB34);
    CHECK_I64(exec_reg_get(&g_cpu, 0, 1), 0xAB);
    /* BUG-088: high-byte writes must preserve bits 63:16 (Intel SDM Vol. 1 §3.4.1.1). */
    g_cpu.gpr[0] = 0x1122334455667788ULL;
    exec_reg_set(&g_cpu, 0, 1, 0xAB);
    CHECK(g_cpu.gpr[0] == 0x112233445566AB88ULL);
    CHECK_STR(exec_reg_name(0, 16, 0), "AX");
    CHECK_STR(exec_reg_name(0, 16, 1), "AH");
}

/* --- 调试命令集访问函数（ADR-0113 / TC-161） -------------------- */
static void memory_and_flag_accessors(void) {
    ExecCpu before;

    setup(0x100, NULL, 0);
    before = g_cpu;
    CHECK(exec_mem_get(&g_cpu, 0x1234) == 0x00);
    exec_mem_set(&g_cpu, 0x1234, 0xAB);
    CHECK(exec_mem_get(&g_cpu, 0x1234) == 0xAB);
    CHECK(exec_mem_get(&g_cpu, 0x1235) == 0x00);
    /* 内存写入不影响 IP/FLAGS/寄存器。 */
    CHECK(g_cpu.ip == before.ip);
    CHECK(g_cpu.flags == before.flags);
    CHECK(memcmp(g_cpu.gpr, before.gpr, sizeof g_cpu.gpr) == 0);

    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 0);
    CHECK(g_cpu.flags == before.flags);
}

/* --- 32/64 位扩展（TC-160） ------------------------------------- */

static void exec32_mov_add_flags(void) {
    /* mov eax,0x1234; add eax,1; inc eax (FF /0); dec eax (FF /1)
     * 0x1234+1 = 0x1235：CF=0、ZF=0、SF=0、PF=0（0x35 有 3 个 1）、
     * AF=0（低半字节 4+1=5 不进位）、OF=0。 */
    static const uint8_t code[] = {0xB8, 0x34, 0x12, 0x00, 0x00, 0x05, 0x01,
                                   0x00, 0x00, 0x00, 0xFF, 0xC0, 0xFF, 0xC8};
    setup_bits(32, 0x100, code, sizeof code);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
    CHECK_I64(g_cpu.ip, 0x105);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1235);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_PF)) != 0); /* 0x35 有 4 个 1，PF=1 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1236);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1235);
}

static void exec32_sib_and_disp32(void) {
    /* eax=0x12345678; ebx=0x2000; esi=2;
     * mov [ebx+esi*4+0x10],eax (89 44 B3 10); mov eax,[ebx+esi*4+0x10]
     * SIB B3: scale=2→4 倍、index=6(ESI)、base=3(EBX)；地址 0x2000+8+0x10=0x2018。 */
    static const uint8_t code[] = {0xB8, 0x78, 0x56, 0x34, 0x12, 0xBB, 0x00, 0x20,
                                   0x00, 0x00, 0xBE, 0x02, 0x00, 0x00, 0x00, 0x89,
                                   0x44, 0xB3, 0x10, 0x8B, 0x44, 0xB3, 0x10};
    setup_bits(32, 0x100, code, sizeof code);
    for (int i = 0; i < 4; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2018], 0x78);
    CHECK_I64(g_mem[0x2019], 0x56);
    CHECK_I64(g_mem[0x201A], 0x34);
    CHECK_I64(g_mem[0x201B], 0x12);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678);

    /* BUG-079: SIB mod=0, base=5 (disp32-only and [index*scale + disp32]).
     * mov byte [0xB8000], 0x41 -> C6 04 25 00 80 0B 00 41 (8 bytes).
     * mov eax, [esi*4 + 0x2000] -> 8B 04 B5 00 20 00 00 (7 bytes). */
    {
        static const uint8_t code2[] = {0xC6, 0x04, 0x25, 0x00, 0x80, 0x0B, 0x00, 0x41,
                                        0x8B, 0x04, 0xB5, 0x00, 0x20, 0x00, 0x00};
        setup_flat_mem(32, 0x1000, g_seg_mem, sizeof g_seg_mem, code2, sizeof code2);
        g_cpu.gpr[EXEC_SI] = 2;
        g_seg_mem[0x2008] = 0x78;
        g_seg_mem[0x2009] = 0x56;
        g_seg_mem[0x200A] = 0x34;
        g_seg_mem[0x200B] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x1008);
        CHECK_I64(g_seg_mem[0xB8000], 0x41);
        CHECK_I64(g_seg_mem[0], 0);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x100F);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678);
    }
}

static void exec64_rex_movabs_and_add(void) {
    /* 48 B8 imm64: movabs rax; 48 05 imm32: add rax,sign-ext(imm32)
     * 0x12345678+1=0x12345679；49 BB: REX.B 把 B3 扩成 B11 → movabs r11,0。 */
    static const uint8_t code[] = {0x48, 0xB8, 0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00,
                                   0x00, 0x48, 0x05, 0x01, 0x00, 0x00, 0x00, 0x49, 0xBB,
                                   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    setup_bits(64, 0x100, code, sizeof code);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678);
    CHECK_I64(g_cpu.ip, 0x10A);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345679);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[11], 0);
}

static void exec64_rex_r_and_sib(void) {
    /* rax=0x1000; r8=1; mov qword [rax+8],0x12345678 (48 C7 40 08 id);
     * mov rax,[rax+r8*8] (4A 8B 04 C0)：REX.W|X，SIB C0 scale=8 index=R8 base=RAX
     * → 0x1000+8，回读 0x12345678。 */
    static const uint8_t code[] = {0x48, 0xB8, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x49,
                                   0xB8, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x48, 0xC7,
                                   0x40, 0x08, 0x78, 0x56, 0x34, 0x12, 0x4A, 0x8B, 0x04, 0xC0};
    setup_bits(64, 0x100, code, sizeof code);
    for (int i = 0; i < 3; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_cpu.gpr[8], 1);
    CHECK_I64(g_mem[0x1008], 0x78);
    CHECK_I64(g_mem[0x100B], 0x12);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678);

    /* BUG-079: 64-bit SIB mod=0, base=5 consumes disp32 and sign-extends to 64 bits.
     * lea rax, [0x12345678]     -> 48 8D 04 25 78 56 34 12
     * lea rbx, [-0x10]          -> 48 8D 1C 25 F0 FF FF FF
     * lea rcx, [r8*4 - 0x20]    -> 4A 8D 0C 85 E0 FF FF FF */
    {
        static const uint8_t code2[] = {
            0x48, 0x8D, 0x04, 0x25, 0x78, 0x56, 0x34, 0x12, 0x48, 0x8D, 0x1C, 0x25,
            0xF0, 0xFF, 0xFF, 0xFF, 0x4A, 0x8D, 0x0C, 0x85, 0xE0, 0xFF, 0xFF, 0xFF,
        };
        setup_bits(64, 0x100, code2, sizeof code2);
        g_cpu.gpr[8] = 0x10;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x108);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x12345678ULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x110);
        CHECK(g_cpu.gpr[EXEC_BX] == 0xFFFFFFFFFFFFFFF0ULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x118);
        CHECK(g_cpu.gpr[EXEC_CX] == 0x20ULL);
    }
}

static void exec64_imm32_sign_extend(void) {
    /* movabs rax,0; add rax,-1（imm32 FFFFFFFF 符号扩展到 64 位）
     * 结果 0xFFFFFFFFFFFFFFFF；SF=1，CF=0（和未超出 64 位）。 */
    static const uint8_t code[] = {0x48, 0xB8, 0,    0,    0,    0,    0,    0,
                                   0,    0,    0x48, 0x05, 0xFF, 0xFF, 0xFF, 0xFF};
    setup_bits(64, 0x100, code, sizeof code);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFFULL);
    CHECK((g_cpu.flags & fl(EXEC_F_SF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
}

static void exec64_stack_width(void) {
    /* movabs rax,0x1234; push rax（8 字节，RSP FFFE→FFF6）;
     * pop r11（41 5B：REX.B 扩 5B），RSP 回到 FFFE。 */
    static const uint8_t code[] = {0x48, 0xB8, 0x34, 0x12, 0, 0, 0, 0, 0, 0, 0x50, 0x41, 0x5B};
    setup_bits(64, 0x100, code, sizeof code);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFFFFFFFFF0ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[11], 0x1234);
    CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFFFFFFFFF8ULL);
}

static void unsupported_prefix_keeps_state(void) {
    /* ADR-0318: 0x67 is now supported; use LOCK NOP (F0 90) to verify rejection
     * leaves CPU state untouched. */
    static const uint8_t code[] = {0xF0, 0x90};
    setup_bits(32, 0x100, code, sizeof code);
    g_cpu.gpr[0] = 0x1234;
    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
}

/* --- TC-418: width-parameterised core characterisation -------------- */

static void exec16_8bit_flags_ah(void) {
    /* mov al,1; mov ah,0x7f; add ah,al (00 C4 → r/m8 += r8): 0x7f + 1 = 0x80
     * CF=0（未超出 8 位）；OF=1（有符号 127+1 溢出）；SF=1；ZF=0；
     * AF=1（0xf+1 低半字节进位）；PF=0（0x80 只有 1 个 1 → 奇数）。 */
    static const uint8_t code[] = {0xB0, 0x01, 0xB4, 0x7F, 0x00, 0xC4};
    setup(0x100, code, sizeof code);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[0], 0x8001); /* AH=0x80，AL 仍为 1 */
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_SF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_AF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_PF)) == 0);
}

static void exec16_sub_overflow_and_mem_inc_dec(void) {
    /* mov ax,0x8000; sub ax,1 → 0x7fff：OF=1、SF=0、ZF=0、CF=0、AF=1
     * mov bx,0x2000; mov word [bx],0xffff (C7 07 FF FF); inc word [bx] (FF 07)
     * → 0x0000：CF 保持（sub 后的 CF=0 不能再被 INC 清掉）；ZF=1、AF=1 */
    static const uint8_t code[] = {0xB8, 0x00, 0x80, 0x2D, 0x01, 0x00, 0xBB, 0x00,
                                   0x20, 0xC7, 0x07, 0xFF, 0xFF, 0xFF, 0x07};
    setup(0x100, code, sizeof code);
    for (int i = 0; i < 4; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_cpu.gpr[0], 0x7FFF);
    CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0); /* 0x8000-1 有符号溢出 */
    CHECK((g_cpu.flags & fl(EXEC_F_SF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_AF)) != 0);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* inc word [bx] */
    CHECK_I64(g_mem[0x2000], 0);
    CHECK_I64(g_mem[0x2001], 0);
    CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0); /* INC 保留 CF */
}

static void exec16_modrm_direct_and_indexed(void) {
    /* mov word [0x2000],0x1234 (C7 06 00 20 34 12)；mov di,0x2000；
     * mov ax,[di] (8B 05) → 0x1234；mov word [bp+si+0x10],ax (89 42 10)：
     * bp=0x1ff0, si=2 → 0x2002 */
    static const uint8_t code[] = {0xC7, 0x06, 0x00, 0x20, 0x34, 0x12, 0xBF, 0x00, 0x20, 0x8B,
                                   0x05, 0xBD, 0xF0, 0x1F, 0xBE, 0x02, 0x00, 0x89, 0x42, 0x10};
    setup(0x100, code, sizeof code);
    for (int i = 0; i < 3; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_cpu.gpr[0], 0x1234);
    for (int i = 0; i < 3; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2002], 0x34);
    CHECK_I64(g_mem[0x2003], 0x12);
}

static void exec64_and_32_shared_flag_semantics(void) {
    /* 64 位：movabs rax,0x7fffffffffffffff; add rax,1 → 0x8000...0
     * CF=0（未超出 64 位）；OF=1（有符号溢出）；SF=1；ZF=0；AF=1；
     * PF=1（低字节 0x00 的 1 的个数为 0，偶数）。 */
    static const uint8_t code64[] = {0x48, 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
                                     0xFF, 0x7F, 0x48, 0x05, 0x01, 0x00, 0x00, 0x00};
    setup_bits(64, 0x100, code64, sizeof code64);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x8000000000000000ULL);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_SF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_AF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_PF)) != 0);

    /* 32 位：mov eax,0xffffffff; add eax,1 → 0：CF=1、OF=0、ZF=1、PF=1、AF=1 */
    static const uint8_t code32[] = {0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0x05, 0x01, 0x00, 0x00, 0x00};
    setup_bits(32, 0x100, code32, sizeof code32);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
    CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_OF)) == 0);
    CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_PF)) != 0);
    CHECK((g_cpu.flags & fl(EXEC_F_AF)) != 0);
}

static void prefix_and_width_semantics(void) {
    /* ADR-0318: 0x67 (address-size override) is accepted in 16/32/64-bit modes. */
    static const uint8_t code67[] = {0x67, 0x90};
    int widths[3] = {16, 32, 64};
    for (int i = 0; i < 3; i++) {
        setup_bits(widths[i], 0x100, code67, sizeof code67);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.ip == 0x102);
    }

    /* 40 在 16 位是 inc ax；在 32 位是 inc eax；在 64 位是 REX 前缀（40 90 = NOP）。 */
    static const uint8_t code40[] = {0x40};
    setup_bits(16, 0x100, code40, sizeof code40);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 1);

    setup_bits(32, 0x100, code40, sizeof code40);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0); /* 32 位 inc 回绕，不污染高位 */

    static const uint8_t code_rex90[] = {0x40, 0x90};
    setup_bits(64, 0x100, code_rex90, sizeof code_rex90);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
    CHECK_I64(g_cpu.ip, 0x102);

    /* 64 位 66 前缀：66 B8 34 12 = mov ax,0x1234，只写低 16 位。 */
    static const uint8_t code66[] = {0x66, 0xB8, 0x34, 0x12};
    setup_bits(64, 0x100, code66, sizeof code66);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFF1234ULL);
}

static void exec_8bit_store_writes_one_byte(void) {
    /* SDM MOV r/m8 imm8 / MOV r/m8 r8: an 8-bit store writes exactly one
     * byte; neighbors keep their values (BUG-064 / TC-418).
     * 32-bit: mov eax,0x2000; mov byte [eax],0x7f (C6 00 7F);
     * mov ecx,0x11223344; mov byte [eax+1],cl (88 48 01). */
    static const uint8_t code32[] = {0xB8, 0x00, 0x20, 0x00, 0x00, 0xC6, 0x00, 0x7F,
                                     0xB9, 0x44, 0x33, 0x22, 0x11, 0x88, 0x48, 0x01};
    setup_bits(32, 0x100, code32, sizeof code32);
    for (int i = 0; i < 4; i++) {
        g_mem[0x2000 + i] = 0xAA;
    }
    for (int i = 0; i < 2; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2000], 0x7F);
    CHECK_I64(g_mem[0x2001], 0xAA);
    CHECK_I64(g_mem[0x2002], 0xAA);
    CHECK_I64(g_mem[0x2003], 0xAA);
    for (int i = 0; i < 2; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2000], 0x7F);
    CHECK_I64(g_mem[0x2001], 0x44);
    CHECK_I64(g_mem[0x2002], 0xAA);
    CHECK_I64(g_mem[0x2003], 0xAA);

    /* 64-bit with REX.W: 48 C6 00 5A must still write one byte only. */
    static const uint8_t code64[] = {0x48, 0xB8, 0x00, 0x20, 0x00, 0x00, 0x00,
                                     0x00, 0x00, 0x00, 0x48, 0xC6, 0x00, 0x5A};
    setup_bits(64, 0x100, code64, sizeof code64);
    for (int i = 0; i < 4; i++) {
        g_mem[0x2000 + i] = 0xBB;
    }
    for (int i = 0; i < 2; i++) {
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK_I64(g_mem[0x2000], 0x5A);
    CHECK_I64(g_mem[0x2001], 0xBB);
    CHECK_I64(g_mem[0x2002], 0xBB);
    CHECK_I64(g_mem[0x2003], 0xBB);
}

static uint8_t g_big_mem[0x20000];

static void exec_init_mem_configurable_flat(void) {
    ExecCpu c;
    CHECK(EXEC_OK == 0);
    CHECK(EXEC_ERR_UNSUPPORTED == 1);
    CHECK(EXEC_ERR_TRUNCATED == 2);
    CHECK(EXEC_ERR_BITS == 3);
    CHECK(EXEC_ERR_HALTED == 4);
    CHECK(EXEC_ERR_MEM_RANGE == 5);

    memset(g_big_mem, 0xEE, sizeof g_big_mem);
    memset(&c, 0x5A, sizeof c);
    CHECK(!exec_init_mem(&c, 16, 0x100, g_big_mem, EXEC_MEM_SIZE - 1));
    CHECK(!exec_init_mem(&c, 8, 0x100, g_big_mem, sizeof g_big_mem));
    CHECK(!exec_init_mem(&c, 16, 0x100, NULL, sizeof g_big_mem));
    CHECK(!exec_init_mem(NULL, 16, 0x100, g_big_mem, sizeof g_big_mem));

    bool ok_init = exec_init_mem(&c, 32, 0x10000, g_big_mem, sizeof g_big_mem);
    CHECK(ok_init);
    if (!ok_init) {
        return;
    }
    CHECK(c.mem_size == sizeof g_big_mem);
    CHECK(c.image_start == 0x10000);
    CHECK(c.ip == 0x10000);

    /* mov eax, 1 (B8 01 00 00 00) loaded above 64 KiB must not wrap to 0. */
    static const uint8_t code[] = {0xB8, 0x01, 0x00, 0x00, 0x00};
    exec_load_image(&c, code, sizeof code);
    CHECK(c.mem[0x10000] == 0xB8);
    CHECK(c.mem[0] == 0xEE);
    CHECK(c.image_len == sizeof code);

    /* Legacy exec_init keeps EXEC_MEM_SIZE. */
    exec_init(&c, 16, 0x100, g_mem);
    CHECK(c.mem_size == EXEC_MEM_SIZE);
    CHECK(c.image_start == 0x100);
}

/* --- TC-477 / ADR-0284 D3/D4: CPU profile gating and CPUID ---------- */

static void cpuid_exec(const CpuDef *profile, int bits, uint32_t leaf, uint32_t subleaf,
                       uint32_t out[4]) {
    static const uint8_t code[] = {0x0F, 0xA2}; /* CPUID */
    setup_bits(bits, 0x100, code, sizeof code);
    g_cpu.profile = profile;
    g_cpu.gpr[EXEC_AX] = leaf;
    g_cpu.gpr[EXEC_CX] = subleaf;
    g_cpu.gpr[EXEC_DX] = 0xDEADBEEFu;
    g_cpu.gpr[EXEC_BX] = 0xCAFEBABEu;
    g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_ZF));
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x102);
    CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_ZF)); /* CPUID leaves flags unchanged */
    out[0] = (uint32_t)g_cpu.gpr[EXEC_AX];
    out[1] = (uint32_t)g_cpu.gpr[EXEC_BX];
    out[2] = (uint32_t)g_cpu.gpr[EXEC_CX];
    out[3] = (uint32_t)g_cpu.gpr[EXEC_DX];
}

static void check_cpuid(const char *profile, int bits, uint32_t leaf, uint32_t subleaf,
                        uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    const CpuDef *p = profile ? cpu_lookup(profile) : NULL;
    CHECK(profile == NULL || p != NULL);
    uint32_t r[4];
    memset(r, 0, sizeof r);
    cpuid_exec(p, bits, leaf, subleaf, r);
    CHECK(r[0] == eax);
    CHECK(r[1] == ebx);
    CHECK(r[2] == ecx);
    CHECK(r[3] == edx);
    if (r[0] != eax || r[1] != ebx || r[2] != ecx || r[3] != edx) {
        fprintf(stderr, "  cpuid profile=%s leaf=%u sub=%u got %08x %08x %08x %08x\n",
                profile ? profile : "(none)", leaf, subleaf, r[0], r[1], r[2], r[3]);
    }
}

static void profile_gating_and_ud_rollback(void) {
    /* Baseline mode gate: 16-bit 8086 executes NOP; 64-bit with a 32-bit-only
     * profile raises EXEC_ERR_UD before any state change. */
    static const uint8_t nop[] = {0x90};
    setup_bits(16, 0x100, nop, sizeof nop);
    g_cpu.profile = cpu_lookup("8086");
    CHECK(g_cpu.profile != NULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x101);

    setup_bits(64, 0x100, nop, sizeof nop);
    g_cpu.profile = cpu_lookup("386dx");
    CHECK(g_cpu.profile != NULL);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

    /* CPUID requires i486 (tools/insns.dat:2603): 8086/386/ISA i386 raise
     * EXEC_ERR_UD with full state rollback. */
    static const uint8_t cpuid_code[] = {0x0F, 0xA2};
    const char *pre486[] = {"8086", "386dx", NULL};
    for (int i = 0; i < 2; i++) {
        setup_bits(16, 0x100, cpuid_code, sizeof cpuid_code);
        g_cpu.profile = cpu_lookup(pre486[i]);
        CHECK(g_cpu.profile != NULL);
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 0x1111;
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.gpr[EXEC_DX] = 0x2222;
        g_cpu.flags = fl(EXEC_F_ZF);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK_I64(g_mem[0x100], 0x0F);
        CHECK_I64(g_mem[0x101], 0xA2);
    }

    setup_bits(16, 0x100, cpuid_code, sizeof cpuid_code);
    g_cpu.profile = cpu_isa_lookup("i386");
    CHECK(g_cpu.profile != NULL);
    before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

    /* ISA i486 executes CPUID (leaf 0 max basic leaf 1 + generic vendor). */
    uint32_t r[4];
    cpuid_exec(cpu_isa_lookup("i486"), 32, 0, 0, r);
    CHECK(r[0] == 1);
    CHECK(r[1] == 0x75746154u);
    CHECK(r[2] == 0x63697265u);
    CHECK(r[3] == 0x6e65476du);
}

static void cpuid_leaves_per_profile(void) {
    uint32_t r[4];

    /* No profile / "all": every leaf returns zeros, no gate applies. */
    memset(r, 0xAA, sizeof r);
    cpuid_exec(NULL, 32, 0, 0, r);
    CHECK(r[0] == 0 && r[1] == 0 && r[2] == 0 && r[3] == 0);
    memset(r, 0xAA, sizeof r);
    cpuid_exec(NULL, 32, 1, 0, r);
    CHECK(r[0] == 0 && r[1] == 0 && r[2] == 0 && r[3] == 0);

    /* 486dx: max basic leaf 1, GenuineIntel, family 4 model 0, FPU bit only. */
    check_cpuid("486dx", 32, 0, 0, 1, 0x756e6547u, 0x6c65746eu, 0x49656e69u);
    check_cpuid("486dx", 32, 1, 0, 0x400, 0, 0, 0x1);
    check_cpuid("486dx", 32, 0x80000000u, 0, 0x80000001u, 0, 0, 0);
    check_cpuid("486dx", 32, 0x80000001u, 0, 0, 0, 0, 0);
    check_cpuid("486dx", 32, 2, 0, 0, 0, 0, 0);

    /* 16-bit real mode CPUID still writes the full 32-bit registers. */
    check_cpuid("486dx", 16, 0, 0, 1, 0x756e6547u, 0x6c65746eu, 0x49656e69u);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x756e6547ULL);

    /* pentium3: family 6 model 0x0E; EDX bits 0/8/23/24/25; ECX bit 13 CX16. */
    check_cpuid("pentium3", 32, 0, 0, 1, 0x756e6547u, 0x6c65746eu, 0x49656e69u);
    check_cpuid("pentium3", 32, 1, 0, 0x6e0, 0, 0x2000, 0x3800101);

    /* haswell: leaf 7 present; vendor intel; leaf 1 ECX/EDX and leaf 7 EBX. */
    check_cpuid("haswell", 64, 0, 0, 7, 0x756e6547u, 0x6c65746eu, 0x49656e69u);
    check_cpuid("haswell", 64, 1, 0, 0x6f0, 0, 0x7ed83203u, 0x7800101u);
    check_cpuid("haswell", 64, 7, 0, 0, 0x129, 0, 0);
    check_cpuid("haswell", 64, 7, 1, 0, 0, 0, 0);
    check_cpuid("haswell", 64, 0x80000000u, 0, 0x80000001u, 0, 0, 0);
    check_cpuid("haswell", 64, 0x80000001u, 0, 0, 0, 0x20, 0x20000800u);

    /* zen4: AuthenticAMD; leaf 7 EBX/ECX/EDX; extended leaf ECX 5/6. */
    check_cpuid("zen4", 64, 0, 0, 7, 0x68747541u, 0x444d4163u, 0x69746e65u);
    check_cpuid("zen4", 64, 1, 0, 0x6f0, 0, 0x7ed83203u, 0x7800101u);
    check_cpuid("zen4", 64, 7, 0, 0, 0xf02f0129u, 0x405f42, 0x100);
    check_cpuid("zen4", 64, 7, 2, 0, 0, 0, 0);
    check_cpuid("zen4", 64, 0x80000001u, 0, 0, 0, 0x60, 0x20000800u);

    /* bulldozer: XOP/FMA4/TBM bits; no leaf 7 keys so max basic leaf is 1. */
    check_cpuid("bulldozer", 64, 0, 0, 1, 0x68747541u, 0x444d4163u, 0x69746e65u);
    check_cpuid("bulldozer", 64, 1, 0, 0x6f0, 0, 0x1ed82203u, 0x7800101u);
    check_cpuid("bulldozer", 64, 7, 0, 0, 0, 0, 0);
    check_cpuid("bulldozer", 64, 0x80000001u, 0, 0, 0, 0x210860u, 0x20000800u);

    /* k6-2: 3DNow! bit 31; no LM/SYSCALL. */
    check_cpuid("k6-2", 32, 0, 0, 1, 0x68747541u, 0x444d4163u, 0x69746e65u);
    check_cpuid("k6-2", 32, 1, 0, 0x500, 0, 0, 0x800001);
    check_cpuid("k6-2", 32, 0x80000001u, 0, 0, 0, 0, 0x80000000u);

    /* generic vendor string; x64 inherits fxsr via sse (TC-486). */
    check_cpuid("x64", 64, 0, 0, 1, 0x75746154u, 0x63697265u, 0x6e65476du);
    check_cpuid("x64", 64, 1, 0, 0x6f0, 0, 0x2000, 0x7000100);

    /* TC-497: excavator exposes PCLMUL (leaf 1 ECX[1]), AVX2 (leaf 7 EBX[5])
     * and BMI2 (leaf 7 EBX[8]) per AMD Family 15h fourth-generation CPUID. */
    {
        const CpuDef *p = cpu_lookup("excavator");
        CHECK(p != NULL);
        cpuid_exec(p, 64, 1, 0, r);
        CHECK((r[2] & (1u << 1)) != 0);
        cpuid_exec(p, 64, 7, 0, r);
        CHECK((r[1] & (1u << 5)) != 0);
        CHECK((r[1] & (1u << 8)) != 0);
    }

    /* ADR-0298 / TC-498: FSGSBASE is CPUID.(EAX=07H,ECX=0):EBX[0] (SDM Vol.2 Table 3-8). */
    cpuid_exec(cpu_lookup("excavator"), 64, 7, 0, r);
    CHECK((r[1] & (1u << 0)) != 0);
    {
        const CpuDef *fsgsbase_isa = cpu_isa_lookup("fsgsbase");
        CHECK(fsgsbase_isa != NULL);
        cpuid_exec(fsgsbase_isa, 64, 0, 0, r);
        CHECK(r[0] == 7);
        cpuid_exec(fsgsbase_isa, 64, 7, 0, r);
        CHECK((r[1] & (1u << 0)) != 0);
    }
    cpuid_exec(cpu_lookup("piledriver"), 64, 7, 0, r);
    CHECK((r[1] & (1u << 0)) == 0);

    /* TC-500: pclmul/fsgsbase backfill across named CPU rows. */
    {
        cpuid_exec(cpu_lookup("steamroller"), 64, 1, 0, r);
        CHECK((r[2] & (1u << 1)) != 0);
        cpuid_exec(cpu_lookup("steamroller"), 64, 7, 0, r);
        CHECK((r[1] & (1u << 0)) != 0);
        cpuid_exec(cpu_lookup("piledriver"), 64, 1, 0, r);
        CHECK((r[2] & (1u << 1)) != 0);
        cpuid_exec(cpu_lookup("zen"), 64, 1, 0, r);
        CHECK((r[2] & (1u << 1)) != 0);
        cpuid_exec(cpu_lookup("zen"), 64, 7, 0, r);
        CHECK((r[1] & (1u << 0)) != 0);
        cpuid_exec(cpu_lookup("westmere"), 64, 1, 0, r);
        CHECK((r[2] & (1u << 1)) != 0);
        cpuid_exec(cpu_lookup("westmere"), 64, 7, 0, r);
        CHECK((r[1] & (1u << 0)) == 0);
        cpuid_exec(cpu_lookup("ivybridge"), 64, 7, 0, r);
        CHECK((r[1] & (1u << 0)) != 0);
    }

    /* TC-501: knl row audit adds aes, pclmul, fma, f16c, bmi2, rdseed, adx,
     * fsgsbase; expected registers derived from src/exec.c CPUID bit rules. */
    check_cpuid("knl", 64, 0, 0, 7, 0x756e6547u, 0x6c65746eu, 0x49656e69u);
    check_cpuid("knl", 64, 1, 0, 0x6f0, 0, 0x7ed83203u, 0x7800101u);
    check_cpuid("knl", 64, 7, 0, 0, 0x1c0d0129u, 0, 0);
    check_cpuid("knl", 64, 7, 1, 0, 0, 0, 0);
    check_cpuid("knl", 64, 0x80000001u, 0, 0, 0, 0x20, 0x20000800u);
}

/* --- TC-477 / ADR-0284 D5: segmented 16-bit translation and A20 ----- */

static void setup_seg(uint64_t org, const uint8_t *code, size_t n, int a20) {
    memset(g_seg_mem, 0, sizeof g_seg_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    CHECK(exec_init_mem(&g_cpu, 16, org, g_seg_mem, sizeof g_seg_mem));
    g_cpu.segmented = true;
    g_cpu.a20_enabled = a20 != 0;
    if (n) {
        exec_load_image(&g_cpu, code, n);
    }
}

static void segmented_translation_and_a20(void) {
    /* CS:IP fetch + immediate fetch: org 0x10000 => IP 0, CS=0x1000. */
    {
        static const uint8_t code[] = {0xB8, 0x34, 0x12, 0xF4}; /* mov ax,0x1234; hlt */
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] /* CS */ = 0x1000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.ip, 3);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.halted);
        CHECK_I64(g_cpu.ip, 4);
    }
    {
        /* Wrong CS: linear 0 is outside [image_start, image_start+image_len). */
        static const uint8_t code[] = {0x90};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] /* CS */ = 0;
        g_cpu.gpr[EXEC_AX] = 0x55;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Direct [disp16] defaults to DS. */
    {
        static const uint8_t code[] = {0x8B, 0x06, 0x10, 0x00}; /* mov ax,[0x10] */
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] /* DS */ = 0x1000;
        g_seg_mem[0x10010] = 0x34;
        g_seg_mem[0x10011] = 0x12;
        g_seg_mem[0x10] = 0x99; /* flat alias must not be read */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.ip, 0x104);
    }

    /* [BP+disp] and [BP+SI] default to SS, not DS. */
    {
        static const uint8_t code[] = {0x8B, 0x46, 0x04, 0x8B, 0x02};
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[3] /* SS */ = 0x2000;
        g_cpu.seg[1] /* DS */ = 0x3000;
        g_cpu.gpr[EXEC_BP] = 0x10;
        g_cpu.gpr[EXEC_SI] = 0x1;
        g_seg_mem[0x20014] = 0x78;
        g_seg_mem[0x20015] = 0x56;
        g_seg_mem[0x30014] = 0x99;
        g_seg_mem[0x20011] = 0xCD;
        g_seg_mem[0x20012] = 0xAB;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x5678);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xABCD);
    }

    /* Segment override: ES prefix redirects [disp16]; last override wins. */
    {
        static const uint8_t code[] = {0x26, 0x8B, 0x06, 0x00, 0x00};
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] /* DS */ = 0x1000;
        g_cpu.seg[2] /* ES */ = 0xB800;
        g_seg_mem[0xB8000] = 0x41;
        g_seg_mem[0xB8001] = 0x07;
        g_seg_mem[0x10000] = 0x22;
        g_seg_mem[0x10001] = 0x22;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0741);
        CHECK_I64(g_cpu.ip, 0x105);
    }
    {
        static const uint8_t code[] = {0x26, 0x3E, 0x8B, 0x06, 0x00, 0x00};
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] /* DS */ = 0x1000;
        g_cpu.seg[2] /* ES */ = 0xB800;
        g_seg_mem[0xB8000] = 0x41;
        g_seg_mem[0xB8001] = 0x07;
        g_seg_mem[0x10000] = 0x34;
        g_seg_mem[0x10001] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.ip, 0x106);
    }
    {
        static const uint8_t code[] = {0x26, 0x89, 0x06, 0x00, 0x00}; /* mov es:[0], ax */
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] /* DS */ = 0x1000;
        g_cpu.seg[2] /* ES */ = 0xB800;
        g_cpu.gpr[EXEC_AX] = 0x0741;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0xB8000], 0x41);
        CHECK_I64(g_seg_mem[0xB8001], 0x07);
        CHECK_I64(g_seg_mem[0x10000], 0x00); /* DS not written */
    }

    /* Stack accesses use SS; call/ret round-trip through SS:SP. */
    {
        static const uint8_t code[] = {0x50, 0x58}; /* push ax; pop ax */
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[3] /* SS */ = 0x2000;
        g_cpu.seg[1] /* DS */ = 0x3000;
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_SP] = 0x20;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x1E);
        CHECK_I64(g_seg_mem[0x2001E], 0x34);
        CHECK_I64(g_seg_mem[0x2001F], 0x12);
        g_cpu.gpr[EXEC_AX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x20);
    }
    {
        static const uint8_t code[] = {0xE8, 0x05, 0x00, 0, 0, 0, 0, 0, 0xC3};
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[3] /* SS */ = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0x20;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x108);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x1E);
        CHECK_I64(g_seg_mem[0x2001E], 0x03);
        CHECK_I64(g_seg_mem[0x2001F], 0x01);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x20);
    }

    /* A20: DS=0xFFFF offset 0x10 -> linear 0x100000 (on) or 0x00000 (off). */
    {
        static const uint8_t code[] = {0x8B, 0x06, 0x10, 0x00};
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] /* DS */ = 0xFFFF;
        g_seg_mem[0x100000] = 0x11;
        g_seg_mem[0x100001] = 0x11;
        g_seg_mem[0x00000] = 0x22;
        g_seg_mem[0x00001] = 0x22;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1111);

        setup_seg(0x100, code, sizeof code, 0);
        g_cpu.seg[1] /* DS */ = 0xFFFF;
        g_seg_mem[0x100000] = 0x11;
        g_seg_mem[0x100001] = 0x11;
        g_seg_mem[0x00000] = 0x22;
        g_seg_mem[0x00001] = 0x22;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x2222);
    }

    /* Flat mode ignores segment registers and still rejects override prefixes. */
    {
        static const uint8_t code[] = {0x8B, 0x06, 0x10, 0x00};
        setup(0x100, code, sizeof code);
        g_cpu.seg[1] /* DS */ = 0x1000;
        g_mem[0x10] = 0x78;
        g_mem[0x11] = 0x56;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x5678);
    }
    {
        static const uint8_t code[] = {0x26, 0x90};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        setup_bits(32, 0x100, code, sizeof code);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Failed segmented data write rolls back state and memory (A20 on ->
     * linear 0x100020 >= 64 KiB mem_size). */
    {
        static const uint8_t code[] = {0x89, 0x06, 0x20, 0x00};
        memset(g_mem, 0, sizeof g_mem);
        memset(&g_cpu, 0, sizeof g_cpu);
        CHECK(exec_init_mem(&g_cpu, 16, 0x100, g_mem, sizeof g_mem));
        g_cpu.segmented = true;
        g_cpu.a20_enabled = true;
        exec_load_image(&g_cpu, code, sizeof code);
        g_cpu.seg[1] /* DS */ = 0xFFFF;
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_mem[0x20] = 0x77;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK_I64(g_mem[0x20], 0x77);
    }
}

/* --- TC-478 / ADR-0285 Slice A: port I/O hooks --------------------- */

typedef struct {
    int in_calls;
    int out_calls;
    uint16_t in_port;
    uint16_t out_port;
    int in_width;
    int out_width;
    uint32_t out_value;
    uint32_t in_return;
} PortLog;

static uint32_t port_in_stub(void *user, uint16_t port, int width) {
    PortLog *p = (PortLog *)user;
    p->in_calls++;
    p->in_port = port;
    p->in_width = width;
    return p->in_return;
}

static void port_out_stub(void *user, uint16_t port, int width, uint32_t value) {
    PortLog *p = (PortLog *)user;
    p->out_calls++;
    p->out_port = port;
    p->out_width = width;
    p->out_value = value;
}

static void port_io_hooks_and_rejection(void) {
    /* IN AL, 0x60 (E4 60; SDM Vol.2 IN): imm8 port zero-extended, width 1. */
    {
        static const uint8_t code[] = {0xE4, 0x60};
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0x1234ABCDu;
        g_cpu.gpr[EXEC_AX] = 0x5500;
        g_cpu.flags = 0x0341;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_calls, 1);
        CHECK_I64(log.in_port, 0x60);
        CHECK_I64(log.in_width, 1);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x55CD); /* AL = low byte of return */
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.flags, 0x0341); /* flags unchanged */
    }

    /* IN AX, 0x40 (E5 40) in 16-bit mode: width 2. */
    {
        static const uint8_t code[] = {0xE5, 0x40};
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0xDEADBEEFu;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_width, 2);
        CHECK_I64(log.in_port, 0x40);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xBEEF);
    }

    /* 66 E5 40 in 32-bit mode: width 2; plain E5 40: width 4. */
    {
        static const uint8_t code[] = {0x66, 0xE5, 0x40};
        setup_bits(32, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0xDEADBEEFu;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_width, 2);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xBEEF);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    {
        static const uint8_t code[] = {0xE5, 0x40};
        setup_bits(32, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0x12345678u;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_width, 4);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678);
    }

    /* DX forms: port = low 16 bits of DX; ED is width 2 in 16-bit, 4 in 32/64. */
    {
        static const uint8_t code[] = {0xED};
        setup_bits(32, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0xCAFEBABEu;
        g_cpu.gpr[EXEC_DX] = 0x12345678;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_port, 0x5678);
        CHECK_I64(log.in_width, 4);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xCAFEBABE);
        CHECK_I64(g_cpu.ip, 0x101);
    }
    {
        static const uint8_t code[] = {0xED};
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0x11112222u;
        g_cpu.gpr[EXEC_DX] = 0x12345678;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_port, 0x5678);
        CHECK_I64(log.in_width, 2);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x2222);
    }
    /* 64-bit: REX.W is ignored (no 64-bit port form), 66 still selects 2. */
    {
        static const uint8_t code[] = {0x48, 0xED};
        setup_bits(64, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0x89ABCDEFu;
        g_cpu.gpr[EXEC_DX] = 0xABCD;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_port, 0xABCD);
        CHECK_I64(log.in_width, 4);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x89ABCDEF);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    {
        static const uint8_t code[] = {0x66, 0xED};
        setup_bits(64, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0x89ABCDEFu;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_width, 2);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xCDEF);
    }

    /* OUT imm8/DX forms pass the width-masked accumulator. */
    {
        static const uint8_t code[] = {0xE6, 0x60}; /* out 0x60, al */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = 0x0041;
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.out_calls, 1);
        CHECK_I64(log.out_port, 0x60);
        CHECK_I64(log.out_width, 1);
        CHECK_I64(log.out_value, 0x34);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.flags, 0x0041);
    }
    {
        static const uint8_t code[] = {0xE7, 0x61}; /* 16-bit out 0x61, ax */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.out_port, 0x61);
        CHECK_I64(log.out_width, 2);
        CHECK_I64(log.out_value, 0x1234);
    }
    {
        static const uint8_t code[] = {0xEF}; /* 32-bit out dx, eax */
        setup_bits(32, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_DX] = 0x1234ABCD;
        g_cpu.gpr[EXEC_AX] = 0xDEADBEEF;
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.out_port, 0xABCD);
        CHECK_I64(log.out_width, 4);
        CHECK_I64(log.out_value, 0xDEADBEEF);
    }
    {
        static const uint8_t code[] = {0xEE}; /* out dx, al */
        setup_bits(32, 0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_DX] = 0x12345678;
        g_cpu.gpr[EXEC_AX] = 0x123456AB;
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.out_port, 0x5678);
        CHECK_I64(log.out_width, 1);
        CHECK_I64(log.out_value, 0xAB);
    }

    /* BUG-097 (TC-561): 0x66 overrides 16-bit IN/OUT (0xE5/0xE7/0xED/0xEF) to 32-bit. */
    {
        static const uint8_t code[] = {0x66, 0xE5, 0x40}; /* in eax, 0x40 */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        log.in_return = 0x12345678u;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_port, 0x40);
        CHECK_I64(log.in_width, 4);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678);
    }
    {
        static const uint8_t code[] = {0x66, 0xE7, 0x40}; /* out 0x40, eax */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_AX] = 0x80001234u;
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.out_port, 0x40);
        CHECK_I64(log.out_width, 4);
        CHECK_I64(log.out_value, 0x80001234u);
    }
    {
        static const uint8_t code[] = {0x66, 0xED}; /* in eax, dx */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_DX] = 0x0CFCu;
        log.in_return = 0x12378086u;
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.in_port, 0x0CFCu);
        CHECK_I64(log.in_width, 4);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12378086u);
    }
    {
        static const uint8_t code[] = {0x66, 0xEF}; /* out dx, eax */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        g_cpu.gpr[EXEC_DX] = 0x0CF8u;
        g_cpu.gpr[EXEC_AX] = 0x80000000u;
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(log.out_port, 0x0CF8u);
        CHECK_I64(log.out_width, 4);
        CHECK_I64(log.out_value, 0x80000000u);
    }

    /* Missing direction callback rejects with zero state change. */
    {
        static const uint8_t code[] = {0xE4, 0x60};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0xE6, 0x60};
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(log.in_calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0xE4, 0x60};
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        exec_set_port_cb(&g_cpu, NULL, port_out_stub, &log);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(log.out_calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Truncated port immediate: rejected before any callback runs. */
    {
        static const uint8_t code[] = {0xE4};
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        exec_set_port_cb(&g_cpu, port_in_stub, port_out_stub, &log);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK_I64(log.in_calls, 0);
        CHECK_I64(log.out_calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

/* --- TC-478 / ADR-0285 Slice B: traps and real-mode interrupt frame --- */

typedef struct {
    int calls;
    int kind;
    int vector;
    int ret;
} TrapLog;

static int trap_stub(void *user, int kind, int vector) {
    TrapLog *t = (TrapLog *)user;
    t->calls++;
    t->kind = kind;
    t->vector = vector;
    return t->ret;
}

typedef struct {
    int n;
    uint64_t addr[16];
    uint8_t old_b[16];
    uint8_t new_b[16];
} ExecWriteLog;

static void exec_write_log_cb(void *user, uint64_t addr, uint8_t old_b, uint8_t new_b) {
    ExecWriteLog *w = (ExecWriteLog *)user;
    if (w->n < 16) {
        w->addr[w->n] = addr;
        w->old_b[w->n] = old_b;
        w->new_b[w->n] = new_b;
    }
    w->n++;
}

static void setup_seg_small(uint64_t org, const uint8_t *code, size_t n) {
    memset(g_mem, 0, sizeof g_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    CHECK(exec_init_mem(&g_cpu, 16, org, g_mem, sizeof g_mem));
    g_cpu.segmented = true;
    g_cpu.a20_enabled = true;
    if (n) {
        exec_load_image(&g_cpu, code, n);
    }
}

static void traps_ivt_and_flags(void) {
    /* INT 0x21 in segmented 16-bit mode (SDM Vol.1 §6.4): push FLAGS, CS, IP;
     * clear IF/TF; load CS:IP from the raw linear IVT at vector*4. */
    {
        static const uint8_t code[] = {0xCD, 0x21};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] /* CS */ = 0x1000;
        g_cpu.seg[3] /* SS */ = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341;   /* IF(0x200) | TF(0x100) | ZF(0x40) | CF(0x1) */
        g_seg_mem[0x84] = 0x00; /* IVT[0x21].IP = 0x0200 */
        g_seg_mem[0x85] = 0x02;
        g_seg_mem[0x86] = 0x00; /* IVT[0x21].CS = 0x3000 */
        g_seg_mem[0x87] = 0x30;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2); /* SP - 6 */
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.ip, 0x0200);
        CHECK_I64(g_cpu.flags, 0x0041);      /* IF/TF cleared, other bits kept */
        CHECK_I64(g_seg_mem[0x2FFF2], 0x02); /* pushed return IP = 0x0002 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00); /* pushed CS = 0x1000 */
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41); /* pushed FLAGS = 0x0341 */
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
    }

    /* Host trap callback returning non-zero: no frame, IP advances, works in
     * flat and 32-bit modes; callback returning 0 falls through. */
    {
        static const uint8_t code[] = {0xCD, 0x21, 0xCC};
        setup(0x100, code, sizeof code);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        g_cpu.gpr[EXEC_SP] = 0x200;
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.calls, 1);
        CHECK_I64(tl.kind, EXEC_TRAP_INT);
        CHECK_I64(tl.vector, 0x21);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x200);
        CHECK_I64(g_cpu.flags, 0x0341);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* INT3 */
        CHECK_I64(tl.calls, 2);
        CHECK_I64(tl.vector, 3);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    {
        static const uint8_t code[] = {0xCD, 0x21};
        setup_bits(32, 0x100, code, sizeof code);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.calls, 1);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    {
        /* Flat mode with no callback (or callback returning 0): unsupported. */
        static const uint8_t code[] = {0xCD, 0x21};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 0;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(tl.calls, 1); /* callback queried, then rejected */
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        /* Callback returning 0 in segmented mode still delivers via the IVT. */
        static const uint8_t code[] = {0xCD, 0x21};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_seg_mem[0x84] = 0x00;
        g_seg_mem[0x85] = 0x02;
        g_seg_mem[0x86] = 0x00;
        g_seg_mem[0x87] = 0x30;
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 0;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.calls, 1);
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.ip, 0x0200);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
    }

    /* INT3 default delivery: vector 3, one-byte return IP. */
    {
        static const uint8_t code[] = {0xCC};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0300;   /* IF | TF */
        g_seg_mem[0x0C] = 0x11; /* IVT[3].IP = 0x1111 */
        g_seg_mem[0x0D] = 0x11;
        g_seg_mem[0x0E] = 0x22; /* IVT[3].CS = 0x2222 */
        g_seg_mem[0x0F] = 0x22;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[0], 0x2222);
        CHECK_I64(g_cpu.ip, 0x1111);
        CHECK_I64(g_cpu.flags, 0);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x01); /* return IP = 1 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00); /* CS = 0x1000 */
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x00); /* FLAGS = 0x0300 */
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
    }

    /* 16-bit SP wrap on delivery: SP=2 -> pushes at 0, 0xFFFE, 0xFFFC. */
    {
        static const uint8_t code[] = {0xCD, 0x21};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0x0002;
        g_cpu.flags = 0x0341;
        g_seg_mem[0x84] = 0x00;
        g_seg_mem[0x85] = 0x02;
        g_seg_mem[0x86] = 0x00;
        g_seg_mem[0x87] = 0x30;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
        CHECK_I64(g_seg_mem[0x20000], 0x41); /* FLAGS at SP-2 = 0x0000 */
        CHECK_I64(g_seg_mem[0x20001], 0x03);
        CHECK_I64(g_seg_mem[0x2FFFE], 0x00); /* CS at 0xFFFE */
        CHECK_I64(g_seg_mem[0x2FFFF], 0x10);
        CHECK_I64(g_seg_mem[0x2FFFC], 0x02); /* IP at 0xFFFC */
        CHECK_I64(g_seg_mem[0x2FFFD], 0x00);
    }

    /* IRET restores IP, CS and all 16 flag bits and advances SP by 6. */
    {
        static const uint8_t code[] = {0xCF};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0x20;
        g_cpu.flags = 0;
        g_seg_mem[0x20020] = 0x34; /* IP = 0x1234 */
        g_seg_mem[0x20021] = 0x12;
        g_seg_mem[0x20022] = 0x00; /* CS = 0x4000 */
        g_seg_mem[0x20023] = 0x40;
        g_seg_mem[0x20024] = 0x41; /* FLAGS = 0x0341 */
        g_seg_mem[0x20025] = 0x03;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x1234);
        CHECK_I64(g_cpu.seg[0], 0x4000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x26);
        CHECK_I64(g_cpu.flags, 0x0341);
    }
    {
        /* IRET is segmented 16-bit only. */
        static const uint8_t code[] = {0xCF};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        setup_bits(32, 0x100, code, sizeof code);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* STI/CLI toggle IF only in all modes. */
    {
        static const uint8_t code[] = {0xFB, 0xFA};
        setup(0x100, code, sizeof code);
        g_cpu.flags = 0x0041;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0241);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0041);
        CHECK_I64(g_cpu.ip, 0x102);

        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0200);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0);

        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0200);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0);
    }

    /* SYSCALL: 64-bit host trap only, IP advances by 2, no register change. */
    {
        static const uint8_t code[] = {0x0F, 0x05};
        setup_bits(64, 0x100, code, sizeof code);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        g_cpu.gpr[EXEC_AX] = 0x1111;
        g_cpu.gpr[EXEC_CX] = 0x2222;
        g_cpu.gpr[11] = 0x3333; /* R11 slot: gpr[8..15] = R8..R15 */
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.calls, 1);
        CHECK_I64(tl.kind, EXEC_TRAP_SYSCALL);
        CHECK_I64(tl.vector, 0);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1111);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0x2222);
        CHECK_I64(g_cpu.gpr[11], 0x3333);
        CHECK_I64(g_cpu.flags, 0x0341);
    }
    {
        /* Unhandled SYSCALL (no callback or callback returns 0) is unsupported. */
        static const uint8_t code[] = {0x0F, 0x05};
        setup_bits(64, 0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 0;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(tl.calls, 1);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        /* 32-bit 0F 05 stays unsupported; callback is not consulted. */
        static const uint8_t code[] = {0x0F, 0x05};
        setup_bits(32, 0x100, code, sizeof code);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(tl.calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Truncated INT immediate: rejected before the trap callback runs. */
    {
        static const uint8_t code[] = {0xCD};
        setup(0x100, code, sizeof code);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK_I64(tl.calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* #UD is unchanged and never consults the trap hook. */
    {
        static const uint8_t code[] = {0x0F, 0xA2};
        setup_bits(16, 0x100, code, sizeof code);
        g_cpu.profile = cpu_lookup("386dx");
        CHECK(g_cpu.profile != NULL);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
        CHECK_I64(tl.calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Stack bounds failure: EXEC_ERR_MEM_RANGE with full rollback, zero writes. */
    {
        static const uint8_t code[] = {0xCD, 0x21};
        setup_seg_small(0x100, code, sizeof code);
        g_cpu.seg[0] /* CS */ = 0;
        g_cpu.seg[3] /* SS */ = 0xFFFF;
        g_cpu.gpr[EXEC_SP] = 0x0010;
        g_mem[0x84] = 0x00; /* valid IVT so only the stack is out of range */
        g_mem[0x85] = 0x02;
        g_mem[0x86] = 0x00;
        g_mem[0x87] = 0x30;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(wl.n, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK_I64(g_mem[0x84], 0x00);
    }
    {
        /* IRET stack bounds failure rolls back fully. */
        static const uint8_t code[] = {0xCF};
        setup_seg_small(0x100, code, sizeof code);
        g_cpu.seg[0] = 0;
        g_cpu.seg[3] = 0xFFFF;
        g_cpu.gpr[EXEC_SP] = 0x0010;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

/* --- TC-478 / ADR-0285 Slice C: IRQ injection, halted, counters ------- */

static void irq_injection_and_halted_and_counters(void) {
    /* inject_irq argument validation: NULL, wrong mode, bad vector. */
    CHECK(exec_inject_irq(NULL, 0) == -1);
    {
        static const uint8_t code[] = {0x90};
        setup(0x100, code, sizeof code); /* flat 16-bit */
        CHECK(exec_inject_irq(&g_cpu, 0) == -1);
        setup_bits(32, 0x100, code, sizeof code);
        CHECK(exec_inject_irq(&g_cpu, 0) == -1);
        setup_bits(64, 0x100, code, sizeof code);
        CHECK(exec_inject_irq(&g_cpu, 0) == -1);
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.flags = fl(EXEC_F_IF);
        CHECK(exec_inject_irq(&g_cpu, -1) == -1);
        CHECK(exec_inject_irq(&g_cpu, 256) == -1);
    }

    /* IF=0: masked (7) with zero state change; a halted CPU stays halted. */
    {
        static const uint8_t code[] = {0x90};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0; /* IF=0 */
        g_cpu.halted = true;
        ExecCpu before = g_cpu;
        CHECK_I64(exec_inject_irq(&g_cpu, 0x21), EXEC_ERR_IRQ_MASKED);
        CHECK_I64(exec_inject_irq(&g_cpu, 0x21), 7);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK(g_cpu.halted);
    }

    /* IF=1: IVT frame delivered, halted cleared, 6 changed bytes reported. */
    {
        static const uint8_t code[] = {0x90};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1111;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.ip = 0x1234;
        g_cpu.flags = 0x0341; /* IF | TF | ZF | CF */
        g_cpu.halted = true;
        g_seg_mem[0x84] = 0x00; /* IVT[0x21].IP = 0x0200 */
        g_seg_mem[0x85] = 0x02;
        g_seg_mem[0x86] = 0x00; /* IVT[0x21].CS = 0x3000 */
        g_seg_mem[0x87] = 0x30;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_inject_irq(&g_cpu, 0x21) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x0200);
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041);
        CHECK(!g_cpu.halted);
        CHECK_I64(wl.n, 6);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x34); /* pushed IP = 0x1234 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x12);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x11); /* pushed CS = 0x1111 */
        CHECK_I64(g_seg_mem[0x2FFF5], 0x11);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41); /* pushed FLAGS = 0x0341 */
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
        CHECK_I64(exec_insn_count(&g_cpu), 0); /* inject_irq never counts */
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
    }

    /* Stack out of range: MEM_RANGE with full rollback and zero callbacks. */
    {
        static const uint8_t code[] = {0x90};
        setup_seg_small(0x100, code, sizeof code);
        g_cpu.seg[0] = 0;
        g_cpu.seg[3] = 0xFFFF;
        g_cpu.gpr[EXEC_SP] = 0x0010;
        g_cpu.flags = fl(EXEC_F_IF);
        g_cpu.halted = true;
        g_mem[0x84] = 0x00;
        g_mem[0x85] = 0x02;
        g_mem[0x86] = 0x00;
        g_mem[0x87] = 0x30;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        ExecCpu before = g_cpu;
        CHECK(exec_inject_irq(&g_cpu, 0x21) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(wl.n, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK(g_cpu.halted);
    }

    /* Halted enforcement in 32/64-bit modes (ADR-0285 D4 rule 5). */
    {
        static const uint8_t code[] = {0xF4, 0x90};
        setup_bits(32, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* HLT advances IP */
        CHECK(g_cpu.halted);
        CHECK_I64(g_cpu.ip, 0x101);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_HALTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        setup_bits(64, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.halted);
        CHECK_I64(g_cpu.ip, 0x101);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_HALTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Counter model examples (ADR-0285 D4 rule 6). */
    {
        static const uint8_t code[] = {0x90}; /* NOP -> 1/1 */
        setup(0x100, code, sizeof code);
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    {
        static const uint8_t code[] = {0x89, 0x07}; /* mov [bx], ax -> 1/3 */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0x50}; /* push ax -> 1/3 */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0xE4, 0x60}; /* in al, imm8 -> 1/2 */
        setup(0x100, code, sizeof code);
        PortLog log;
        memset(&log, 0, sizeof log);
        exec_set_port_cb(&g_cpu, port_in_stub, NULL, &log);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    {
        static const uint8_t code[] = {0xCD, 0x21}; /* int 21h IVT -> 1/11 */
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_seg_mem[0x84] = 0x00;
        g_seg_mem[0x85] = 0x02;
        g_seg_mem[0x86] = 0x00;
        g_seg_mem[0x87] = 0x30;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 11);
    }
    {
        static const uint8_t code[] = {0xE4, 0x60}; /* failed IN -> 0/0 */
        setup(0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
    }
    CHECK_I64(exec_insn_count(NULL), 0);
    CHECK_I64(exec_cycle_count(NULL), 0);
    CHECK_STR(exec_result_message(EXEC_ERR_IRQ_MASKED), "interrupt masked by IF=0");
}

/* --- TC-479 / ADR-0286 Slice A: integer ALU completion ----------------- */

static void phase4_alu_logic_test_not_neg(void) {
    /* xor eax, eax (31 C0): EAX=0, ZF=1, PF=1, CF=OF=0, AF unchanged. */
    {
        static const uint8_t code[] = {0x31, 0xC0};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12345678;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) |
                                 fl(EXEC_F_SF) | fl(EXEC_F_OF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.ip, 0x102);
        /* CF=OF=SF=ZF cleared, ZF/PF set from result 0, AF kept. */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF));
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* and rax, 0x5f (48 83 E0 5F): group-1 /4 sign-extended imm8 mask. */
    {
        static const uint8_t code[] = {0x48, 0x83, 0xE0, 0x5F};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFULL;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) |
                                 fl(EXEC_F_ZF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x5FULL);
        /* 0x5F has 6 bits set -> PF=1; SF/ZF=0; CF=OF=0; AF unchanged. */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_AF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* or bx, cx (09 CB) 16-bit register form; flags CF=OF=0, PF=1. */
    {
        static const uint8_t code[] = {0x09, 0xCB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x0F00;
        g_cpu.gpr[EXEC_CX] = 0x00F0;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_ZF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x0FF0);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0x00F0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF)); /* low byte 0xF0 has 4 ones */
    }
    /* and ax, bx (21 D8); and al, bl (20 D8) 8-bit register bank. */
    {
        static const uint8_t code[] = {0x21, 0xD8, 0x20, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFF00;
        g_cpu.gpr[EXEC_BX] = 0x0FF0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0F00);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF)); /* low byte 0 */
        g_cpu.gpr[EXEC_AX] = 0x12F0;
        g_cpu.gpr[EXEC_BX] = 0x013C;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1230); /* AH preserved */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF)); /* 0x30 has 2 ones -> even parity */
    }
    /* or al, 1 (0C 01); or ax, 0x0100 (0D 00 01) accumulator immediates. */
    {
        static const uint8_t code[] = {0x0C, 0x01, 0x0D, 0x00, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0080;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0081);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_SF));
        g_cpu.gpr[EXEC_AX] = 0x000F;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x010F);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF));
    }
    /* xor al, 0xFF (34 FF); xor ax, 0x1234 (35 34 12); xor bx, ax (31 C3). */
    {
        static const uint8_t code[] = {0x34, 0xFF, 0x35, 0x34, 0x12, 0x31, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x120F;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12F0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_SF));
        g_cpu.gpr[EXEC_AX] = 0xFFFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xEDCB); /* 0xFFFF ^ 0x1234 */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF)); /* 0xCB has 5 ones -> PF=0 */
        g_cpu.gpr[EXEC_BX] = 0xFF00;
        g_cpu.gpr[EXEC_AX] = 0x0FF0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0xF0F0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_SF));
    }
    /* test al, 1 (A8 01): result 0 -> ZF=PF=1, CF=OF=0, AF unchanged. */
    {
        static const uint8_t code[] = {0xA8, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12FE;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12FE); /* TEST writes no operand */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* test bx, cx (85 CB): 0x00F1 & 0x0F01 = 0x0001 -> ZF=0, PF=0. */
    {
        static const uint8_t code[] = {0x85, 0xCB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x00F1;
        g_cpu.gpr[EXEC_CX] = 0x0F01;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF) | fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x00F1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_AF));
    }
    /* test word [bx], 5 (F7 07 05 00): memory read only, cycle 1+2. */
    {
        static const uint8_t code[] = {0xF7, 0x07, 0x05, 0x00};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x10;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x10); /* 0x10 & 5 = 0, memory untouched */
        CHECK_I64(g_mem[0x2001], 0x00);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* test byte [bx], 1 (F6 07 01) and /1 alias (F6 0F 01): both TEST. */
    {
        static const uint8_t code[] = {0xF6, 0x07, 0x01, 0xF6, 0x0F, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0xFE;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_ZF)); /* 0xFE & 1 = 0 */
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
        g_mem[0x2000] = 0x01;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0); /* 0x01 & 1 = 1: ZF=PF=SF=0 */
        CHECK_I64(exec_cycle_count(&g_cpu), 4);
    }
    /* not byte [bx] (F6 17): flags unchanged, cycle 1+1+1. */
    {
        static const uint8_t code[] = {0xF6, 0x17};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x0F;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) |
                                 fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0xF0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) |
                                   fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* not ax (F7 D0): 0x00FF -> 0xFF00, flags unchanged. */
    {
        static const uint8_t code[] = {0xF7, 0xD0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x00FF;
        g_cpu.flags = fl(EXEC_F_CF) | fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFF00);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
    }
    /* neg word [bx] (F7 1F): 1 -> 0xFFFF, CF=1, OF=0, SF=1, AF=1, PF=1. */
    {
        static const uint8_t code[] = {0xF7, 0x1F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x01;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0xFF);
        CHECK_I64(g_mem[0x2001], 0xFF);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* neg ax (F7 D8): 0x8000 -> 0x8000 with OF=1, CF=1; 0 -> 0 with CF=0. */
    {
        static const uint8_t code[] = {0xF7, 0xD8, 0xF7, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x8000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
        g_cpu.gpr[EXEC_AX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
    }
}

static void phase4_alu_shifts(void) {
    /* shl word [bx], 1 (D1 27): 0x8001 -> 0x0002, CF=1, OF=MSB(result)^CF=1. */
    {
        static const uint8_t code[] = {0xD1, 0x27};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x01;
        g_mem[0x2001] = 0x80;
        g_cpu.flags = fl(EXEC_F_AF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x02);
        CHECK_I64(g_mem[0x2001], 0x00);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_OF));
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* shl rdx, 1 (48 D1 E2): 64-bit MSB out -> CF=1, OF=1, result 2. */
    {
        static const uint8_t code[] = {0x48, 0xD1, 0xE2};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0x8000000000000001ULL;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_DX] == 2ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* shr ebx, 11 (C1 EB 0B): CF=bit10=1, OF unchanged (count != 1). */
    {
        static const uint8_t code[] = {0xC1, 0xEB, 0x0B};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0xFFFFFFFFULL;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x001FFFFF);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_CF) | fl(EXEC_F_PF));
    }
    /* sar al, 3 (C0 F8 03): 0x80 -> 0xF0, CF=0, OF unchanged, SF=PF=1. */
    {
        static const uint8_t code[] = {0xC0, 0xF8, 0x03};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1280;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12F0); /* AH preserved */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
    }
    /* shl ax, cl (D3 E0) with CL=32: masked count 0 -> no-op, flags kept. */
    {
        static const uint8_t code[] = {0xD3, 0xE0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_CX] = 0x0020;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) |
                                 fl(EXEC_F_SF) | fl(EXEC_F_OF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) |
                                   fl(EXEC_F_SF) | fl(EXEC_F_OF));
        CHECK_I64(g_cpu.ip, 0x102);
    }
    /* shl eax, 33 (C1 E0 21): masked count 1 -> result 2, CF=0, OF=0. */
    {
        static const uint8_t code[] = {0xC1, 0xE0, 0x21};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 2);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_AF));
    }
    /* shl ax, cl with CL=16 (count == operand size): result 0, CF=bit0=1. */
    {
        static const uint8_t code[] = {0xD3, 0xE0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8001;
        g_cpu.gpr[EXEC_CX] = 0x0010;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        /* OF unchanged (count != 1); CF=1, ZF=1, PF=1. */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_CF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF));
    }
    /* shr byte [bx], 1 (D0 2F): 0x01 -> 0, CF=1, OF=MSB(original)=0. */
    {
        static const uint8_t code[] = {0xD0, 0x2F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x01;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* sar ax, 1 (D1 F8): 0x8000 -> 0xC000, CF=0, OF=0, SF=1, PF=1. */
    {
        static const uint8_t code[] = {0xD1, 0xF8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xC000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF) | fl(EXEC_F_PF));
    }
    /* shl dl, cl (D2 E2): 0x81 << 1 = 0x02, CF=1, OF=1. */
    {
        static const uint8_t code[] = {0xD2, 0xE2};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0x1281;
        g_cpu.gpr[EXEC_CX] = 0x0001;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x1202); /* DH preserved */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
    }
    /* Undefined shift/rotate reg field /6 remains unsupported (rotates /0../3
     * are covered by phase5_rotates per ADR-0287). */
    {
        static const uint8_t bad[][3] = {
            {0xC0, 0xF0, 0x01}, /* undefined (/6) */
            {0xD0, 0xF0}        /* undefined (/6) */
        };
        static const size_t lens[] = {3, 2};
        for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            setup(0x100, bad[i], lens[i]);
            g_cpu.gpr[EXEC_AX] = 0x1234;
            g_cpu.flags = fl(EXEC_F_CF);
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
    }
    /* Truncated shift immediate (C1 E0 without imm8). */
    {
        static const uint8_t code[] = {0xC1, 0xE0};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

static void phase4_alu_lea_and_group1(void) {
    /* lea bx, [bp+si+4] (8D 5A 04): 16-bit EA = BP + SI + 4, no flags. */
    {
        static const uint8_t code[] = {0x8D, 0x5A, 0x04};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0x1000;
        g_cpu.gpr[EXEC_SI] = 0x0200;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_ZF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x1204);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0x1000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1); /* no data bytes */
    }
    /* lea si, [0x1234] (8D 36 34 12): 16-bit direct disp16 EA. */
    {
        static const uint8_t code[] = {0x8D, 0x36, 0x34, 0x12};
        setup(0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x1234);
    }
    /* lea eax, [ebx+ecx*4+8] (8D 44 8B 08) in 32-bit mode. */
    {
        static const uint8_t code[] = {0x8D, 0x44, 0x8B, 0x08};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x1000;
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1010);
    }
    /* lea rsi, [rel +0x10] (48 8D 35 10 00 00 00): RIP base = next IP. */
    {
        static const uint8_t code[] = {0x48, 0x8D, 0x35, 0x10, 0x00, 0x00, 0x00};
        setup_bits(64, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SI] == 0x100ULL + 7ULL + 0x10ULL);
        CHECK_I64(g_cpu.ip, 0x107);
    }
    /* lea register form (8D C0) -> unsupported, zero state change. */
    {
        static const uint8_t code[] = {0x8D, 0xC0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        setup_bits(64, 0x100, code, sizeof code);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Truncated LEA ModRM (8D alone). */
    {
        static const uint8_t code[] = {0x8D};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* add rdi, 2 (48 83 C7 02) and add ax, -1 (83 C0 FF) sign extension. */
    {
        static const uint8_t code[] = {0x48, 0x83, 0xC7, 0x02};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DI] = 5;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_DI] == 7ULL);
        CHECK_I64(g_cpu.flags, 0); /* 5+2=7: CF=OF=SF=ZF=PF=AF=0 */
    }
    {
        static const uint8_t code[] = {0x83, 0xC0, 0xFF};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFF);
        /* 0 + 0xFFFF: CF=0, OF=0, SF=1, PF=1. */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF) | fl(EXEC_F_PF));
    }
    /* sub bx, 1 (83 EB 01): 0 -> 0xFFFF, CF=1, SF=1, PF=1. */
    {
        static const uint8_t code[] = {0x83, 0xEB, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0xFFFF);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
    }
    /* cmp rcx, 2000 (48 81 F9 D0 07 00 00): ZF=1, RCX unchanged. */
    {
        static const uint8_t code[] = {0x48, 0x81, 0xF9, 0xD0, 0x07, 0x00, 0x00};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 2000;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_CX] == 2000ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.ip, 0x107);
    }
    /* 81 /4 and /6 with sign-extended imm32 in 64-bit mode. */
    {
        static const uint8_t code[] = {0x48, 0x81, 0xE0, 0xFF, 0xFF, 0xFF, 0xFF,
                                       0x48, 0x81, 0xC0, 0xFF, 0xFF, 0xFF, 0xFF};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x1234ULL); /* AND with all-ones mask */
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFFULL); /* 0 + (-1) */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF) | fl(EXEC_F_PF));
    }
    /* 81 /1 or word [bx], 0x1234 (81 0F 34 12): mem RMW cycle 1+2+2. */
    {
        static const uint8_t code[] = {0x81, 0x0F, 0x34, 0x12};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x01;
        g_mem[0x2001] = 0x00;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x35);
        CHECK_I64(g_mem[0x2001], 0x12);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF)); /* 0x35 has 4 ones */
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* 80 /6 xor byte [bx], 0xFF (80 37 FF) and 80 /7 cmp al, 5 (80 F8 05). */
    {
        static const uint8_t code[] = {0x80, 0x37, 0xFF, 0x80, 0xF8, 0x05};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x0F;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0xF0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_SF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
        g_cpu.gpr[EXEC_AX] = 0x1205;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1205); /* CMP writes no operand */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF) | fl(EXEC_F_ZF));
    }
    /* 24 and al, 0x0F: accumulator 8-bit logic immediate. */
    {
        static const uint8_t code[] = {0x24, 0x0F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12FF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x120F);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF)); /* 0x0F has 4 ones */
    }
    /* Group-1 /2 /3 (ADC/SBB) and F6/F7 /4../7 (MUL/IMUL/DIV/IDIV) are
     * covered by phase5_arithmetic_flags_and_divide per ADR-0287. */
    /* Truncated group-1 immediate (81 C0 01 in 16-bit mode). */
    {
        static const uint8_t code[] = {0x81, 0xC0, 0x01};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

/* --- TC-479 / ADR-0286 Slice B: PUSHF/POPF, INTO and segment registers - */

static void phase4_flags_into_and_segments(void) {
    /* PUSHF/POPF round-trip in 16-bit mode (SDM Vol.2 PUSHF/POPF): 2-byte
     * stack slot, all 16 flag bits restored, cycle 1+2. */
    {
        static const uint8_t code[] = {0x9C, 0x9D};
        setup(0x100, code, sizeof code);
        g_cpu.flags = 0x0FD5;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
        CHECK_I64(g_mem[0xFFFC], 0xD5);
        CHECK_I64(g_mem[0xFFFD], 0x0F);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0FD5);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
        CHECK_I64(exec_cycle_count(&g_cpu), 6);
    }
    /* PUSHF in 32-bit mode: 4-byte slot, flags zero-extended. */
    {
        static const uint8_t code[] = {0x9C};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFF8ULL);
        CHECK_I64(g_mem[0xFFF8], 0x41);
        CHECK_I64(g_mem[0xFFF9], 0x03);
        CHECK_I64(g_mem[0xFFFA], 0x00);
        CHECK_I64(g_mem[0xFFFB], 0x00);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* POPF in 32-bit mode writes the popped low 16 bits into FLAGS. */
    {
        static const uint8_t code[] = {0x9D};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFFFFFF8ULL;
        g_mem[0xFFF8] = 0x02;
        g_mem[0xFFF9] = 0x02;
        g_mem[0xFFFA] = 0xFF;
        g_mem[0xFFFB] = 0xFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0202);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFCULL);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* 64-bit PUSHF: 8-byte slot; 66 9C/66 9D use a 2-byte slot. */
    {
        static const uint8_t code[] = {0x9C};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFFFFFFFFF0ULL);
        CHECK_I64(g_mem[0xFFF0], 0x41);
        CHECK_I64(g_mem[0xFFF1], 0x03);
        CHECK_I64(g_mem[0xFFF2], 0x00);
        CHECK_I64(g_mem[0xFFF7], 0x00);
        CHECK_I64(exec_cycle_count(&g_cpu), 9);
    }
    {
        static const uint8_t code[] = {0x66, 0x9C};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFFFFFFFFF6ULL);
        CHECK_I64(g_mem[0xFFF6], 0x41);
        CHECK_I64(g_mem[0xFFF7], 0x03);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0x66, 0x9D};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFFFFFFFFFFFFFF6ULL;
        g_mem[0xFFF6] = 0x02;
        g_mem[0xFFF7] = 0x02;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0202);
        CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFFFFFFFFF8ULL);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* 64-bit POPF (8-byte slot): only the low 16 bits reach FLAGS. */
    {
        static const uint8_t code[] = {0x9D};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFFFFFFFFFFFFFF0ULL;
        g_mem[0xFFF0] = 0x02;
        g_mem[0xFFF1] = 0x02;
        for (int i = 2; i < 8; i++) {
            g_mem[0xFFF0 + i] = 0xFF;
        }
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x0202);
        CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFFFFFFFFF8ULL);
    }

    /* INTO with OF=0: one-byte no-op, flags unchanged, trap hook untouched. */
    {
        static const uint8_t code[] = {0xCE};
        setup(0x100, code, sizeof code);
        g_cpu.flags = fl(EXEC_F_ZF) | fl(EXEC_F_IF);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_IF));
        CHECK_I64(tl.calls, 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* INTO with OF=1 in segmented 16-bit mode: INT 4 frame, pushed IP is the
     * next instruction (0x0001), IF/TF cleared, OF/ZF kept. */
    {
        static const uint8_t code[] = {0xCE};
        setup_seg(0x10000, code, sizeof code, 1);
        g_cpu.seg[0] /* CS */ = 0x1000;
        g_cpu.seg[3] /* SS */ = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_IF) | fl(EXEC_F_TF) | fl(EXEC_F_ZF));
        g_seg_mem[0x10] = 0x00; /* IVT[4].IP = 0x0400 */
        g_seg_mem[0x11] = 0x04;
        g_seg_mem[0x12] = 0x00; /* IVT[4].CS = 0x3000 */
        g_seg_mem[0x13] = 0x30;
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 0; /* queried, falls through to IVT delivery */
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.calls, 1);
        CHECK_I64(tl.kind, EXEC_TRAP_INT);
        CHECK_I64(tl.vector, 4);
        CHECK_I64(g_cpu.ip, 0x0400);
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_ZF));
        CHECK_I64(g_seg_mem[0x2FFF2], 0x01); /* pushed next IP = 0x0001 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00); /* CS = 0x1000 */
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x40); /* FLAGS = 0x0B40 */
        CHECK_I64(g_seg_mem[0x2FFF7], 0x0B);
        CHECK_I64(exec_cycle_count(&g_cpu), 11);
    }
    /* INTO with OF=1 flat 16-bit: unsupported, zero state change. */
    {
        static const uint8_t code[] = {0xCE};
        setup(0x100, code, sizeof code);
        g_cpu.flags = fl(EXEC_F_OF);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* INTO with OF=1 and host trap override: no frame, IP advances. */
    {
        static const uint8_t code[] = {0xCE};
        setup(0x100, code, sizeof code);
        g_cpu.flags = fl(EXEC_F_OF) | fl(EXEC_F_ZF);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.calls, 1);
        CHECK_I64(tl.kind, EXEC_TRAP_INT);
        CHECK_I64(tl.vector, 4);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
    }
    /* INTO in 32-bit mode: OF=0 no-op; OF=1 trap override works; no override
     * is unsupported. 64-bit CE is always unsupported. */
    {
        static const uint8_t code[] = {0xCE};
        setup_bits(32, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* OF=0 */
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = fl(EXEC_F_OF);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(tl.vector, 4);
        CHECK_I64(g_cpu.ip, 0x101);
    }
    {
        static const uint8_t code[] = {0xCE};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.flags = 0; /* OF=0 still invalid in 64-bit mode */
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(tl.calls, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* MOV r/m16, Sreg (8C): register destination uses operand size (ADR-0326 D1 /
     * BUG-098); memory destination stays m16. */
    {
        static const uint8_t code[] = {0x8C, 0xC0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234FFFFULL;
        g_cpu.seg[2] /* ES */ = 0x5678;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678ULL); /* 16-bit mode: upper bits kept */
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    {
        static const uint8_t code[] = {0x66, 0x8C, 0xC0};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11112222ULL;
        g_cpu.seg[2] /* ES */ = 0x3344;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11113344ULL);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    {
        static const uint8_t code[] = {0x48, 0x8C, 0xC0};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
        g_cpu.seg[2] /* ES */ = 0xABCD;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x000000000000ABCDULL);
    }
    /* mov ax, cs (8C C8); mov ax, ds (8C D8) cycle 1. */
    {
        static const uint8_t code[] = {0x8C, 0xC8, 0x8C, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.seg[0] /* CS */ = 0x1000;
        g_cpu.seg[1] /* DS */ = 0x2345;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1000);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x2345);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    /* mov word [bx], ds (8C 1F): memory write 2 bytes, cycle 1+2. */
    {
        static const uint8_t code[] = {0x8C, 0x1F};
        setup(0x100, code, sizeof code);
        g_cpu.seg[1] /* DS */ = 0xABCD;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0xCD);
        CHECK_I64(g_mem[0x2001], 0xAB);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* 8C with reserved reg fields (6/7) -> unsupported (FS/GS execute: ADR-0326 D1). */
    {
        static const uint8_t bad[][2] = {{0x8C, 0xF0}, {0x8C, 0xF8}};
        for (size_t i = 0; i < 2; i++) {
            setup(0x100, bad[i], 2);
            g_cpu.gpr[EXEC_AX] = 0x1234;
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
    }

    /* MOV Sreg, r/m16 (8E): ES/SS/DS loads, fixed 16-bit source. */
    {
        static const uint8_t code[] = {0x8E, 0xC0, 0x8E, 0xD8, 0x8E, 0xD0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12342345ULL;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* mov es, ax */
        CHECK_I64(g_cpu.seg[2], 0x2345);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* mov ds, ax */
        CHECK_I64(g_cpu.seg[1], 0x2345);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* mov ss, ax */
        CHECK_I64(g_cpu.seg[3], 0x2345);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* mov es, word [bx] (8E 07): memory read 2 bytes, cycle 1+2. */
    {
        static const uint8_t code[] = {0x8E, 0x07};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x9A;
        g_mem[0x2001] = 0x78;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[2], 0x789A);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* 66 8E C0 in 32-bit mode: fixed 16-bit source (low half of EAX). */
    {
        static const uint8_t code[] = {0x66, 0x8E, 0xC0};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11112222ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[2], 0x2222);
    }
    /* 8E with reg 1 (CS) or reserved 6/7 -> unsupported (FS/GS execute: ADR-0326 D1). */
    {
        static const uint8_t bad[][2] = {{0x8E, 0xC8}, {0x8E, 0xF0}, {0x8E, 0xF8}};
        for (size_t i = 0; i < 3; i++) {
            setup(0x100, bad[i], 2);
            g_cpu.gpr[EXEC_AX] = 0x1234;
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
    }

    /* PUSH ES/CS/SS/DS (06/0E/16/1E) in 16-bit: 2 bytes each, cycle 3. */
    {
        static const uint8_t code[] = {0x06, 0x0E, 0x16, 0x1E};
        setup(0x100, code, sizeof code);
        g_cpu.seg[2] /* ES */ = 0x1111;
        g_cpu.seg[0] /* CS */ = 0x1000;
        g_cpu.seg[3] /* SS */ = 0x3333;
        g_cpu.seg[1] /* DS */ = 0x4444;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
        CHECK_I64(g_mem[0xFFFC], 0x11);
        CHECK_I64(g_mem[0xFFFD], 0x11);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFA);
        CHECK_I64(g_mem[0xFFFA], 0x00); /* CS = 0x1000 */
        CHECK_I64(g_mem[0xFFFB], 0x10);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0xFFF8], 0x33);
        CHECK_I64(g_mem[0xFFF9], 0x33);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF6);
        CHECK_I64(g_mem[0xFFF6], 0x44);
        CHECK_I64(g_mem[0xFFF7], 0x44);
    }
    /* PUSH ES in 32-bit mode: 4 bytes zero-extended; 64-bit unsupported. */
    {
        static const uint8_t code[] = {0x06};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.seg[2] /* ES */ = 0x1234;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFF8ULL);
        CHECK_I64(g_mem[0xFFF8], 0x34);
        CHECK_I64(g_mem[0xFFF9], 0x12);
        CHECK_I64(g_mem[0xFFFA], 0x00);
        CHECK_I64(g_mem[0xFFFB], 0x00);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    {
        static const uint8_t code[] = {0x06};
        setup_bits(64, 0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD); /* ADR-0326 D3: #UD in 64-bit mode */
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* POP ES/SS/DS (07/17/1F): 16-bit loads low 16 bits, SP += 2. */
    {
        static const uint8_t code[] = {0x07, 0x17, 0x1F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFFC;
        g_mem[0xFFFC] = 0x11;
        g_mem[0xFFFD] = 0x22;
        g_mem[0xFFFE] = 0x33;
        g_mem[0xFFFF] = 0x44;
        g_mem[0x0000] = 0x55;
        g_mem[0x0001] = 0x66;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[2], 0x2211);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[3], 0x4433);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x0000); /* 16-bit SP wrap */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[1], 0x6655);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x0002);
    }
    /* POP SS in 32-bit mode: reads 4 bytes, loads low 16 bits; 64-bit reject. */
    {
        static const uint8_t code[] = {0x17};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFFFFFF8ULL;
        g_mem[0xFFF8] = 0x34;
        g_mem[0xFFF9] = 0x12;
        g_mem[0xFFFA] = 0xFF;
        g_mem[0xFFFB] = 0xFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.seg[3], 0x1234);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFCULL);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    {
        static const uint8_t code[] = {0x1F};
        setup_bits(64, 0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD); /* ADR-0326 D3: #UD in 64-bit mode */
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* PUSH FS now supported (ADR-0325 D3 supersedes ADR-0286 D1's rejection). */
    {
        static const uint8_t code[] = {0x0F, 0xA0};
        setup(0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
        CHECK(g_mem[0xFFFC] == 0 && g_mem[0xFFFD] == 0);
    }
}

/* --- TC-479 / ADR-0286 Slice C: real-mode #UD delivery ---------------- */

static void phase4_real_mode_ud_delivery(void) {
    CHECK_I64(EXEC_ERR_FAULT, 8);
    CHECK_STR(exec_result_message(EXEC_ERR_FAULT),
              "instruction fault delivered through real-mode IVT");

    /* Segmented 16-bit + 8086 profile: CPUID (0F A2) at IP=0x100 raises a
     * profile-gated #UD; the vector-6 frame pushes the faulting IP (not the
     * advanced IP), commits its 6 bytes and leaves counters unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xA2};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("8086");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] /* CS */ = 0x1000;
        g_cpu.seg[3] /* SS */ = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341;   /* IF | TF | ZF | CF */
        g_seg_mem[0x18] = 0x00; /* IVT[6].IP = 0x3000 */
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00; /* IVT[6].CS = 0x2000 */
        g_seg_mem[0x1B] = 0x20;
        for (int i = 0; i < 6; i++) {
            g_seg_mem[0x2FFF2 + i] = 0xFF; /* all 6 frame bytes change */
        }
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1; /* #UD never consults the trap hook */
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(tl.calls, 0);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_cpu.seg[0], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041);      /* IF/TF cleared, ZF/CF kept */
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00); /* faulting IP = 0x0100 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00); /* CS = 0x1000 */
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41); /* FLAGS = 0x0341 */
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
        CHECK_I64(wl.n, 6);
        if (wl.n >= 6) { /* first-touch order: FLAGS, CS, IP */
            CHECK_I64(wl.addr[0], 0x2FFF6);
            CHECK_I64(wl.new_b[0], 0x41);
            CHECK_I64(wl.addr[1], 0x2FFF7);
            CHECK_I64(wl.new_b[1], 0x03);
            CHECK_I64(wl.addr[2], 0x2FFF4);
            CHECK_I64(wl.new_b[2], 0x00);
            CHECK_I64(wl.addr[3], 0x2FFF5);
            CHECK_I64(wl.new_b[3], 0x10);
            CHECK_I64(wl.addr[4], 0x2FFF2);
            CHECK_I64(wl.new_b[4], 0x00);
            CHECK_I64(wl.addr[5], 0x2FFF3);
            CHECK_I64(wl.new_b[5], 0x01);
        }
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(g_cpu.step_data_bytes, 0);
        CHECK_I64(g_cpu.step_port_accesses, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    /* A segment-override prefix before CPUID still pushes the instruction
     * start as the faulting IP (snap_ip, not the post-prefix IP). */
    {
        static const uint8_t code[] = {0x2E, 0x0F, 0xA2};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0;
        g_seg_mem[0x18] = 0x00;
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00;
        g_seg_mem[0x1B] = 0x20;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01); /* IP = 0x0100 */
    }
    /* Delivery ignores IF=0: #UD is a fault, not a maskable interrupt. */
    {
        static const uint8_t code[] = {0x0F, 0xA2};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = fl(EXEC_F_CF); /* IF=0 */
        g_seg_mem[0x18] = 0x00;
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00;
        g_seg_mem[0x1B] = 0x20;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(g_seg_mem[0x2FFF6], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF7], 0x00);
    }
    /* Mode-baseline gate site also delivers (x87 ISA has no i8086 baseline). */
    {
        static const uint8_t code[] = {0x90};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_isa_lookup("x87");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0;
        g_seg_mem[0x18] = 0x00;
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00;
        g_seg_mem[0x1B] = 0x20;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_cpu.seg[0], 0x2000);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
    }
    /* Flat 16-bit + 8086 profile: EXEC_ERR_UD with zero state change. */
    {
        static const uint8_t code[] = {0x0F, 0xA2};
        setup_bits(16, 0x100, code, sizeof code);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.flags = 0x0341;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 32-bit + 386 profile (CPUID requires i486): EXEC_ERR_UD unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xA2};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.profile = cpu_lookup("386dx");
        g_cpu.flags = 0x0341;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 32-bit + 8086 profile: mode-baseline gate -> EXEC_ERR_UD unchanged. */
    {
        static const uint8_t code[] = {0x90};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.profile = cpu_lookup("8086");
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Off-whitelist opcode and invalid form never deliver in segmented mode. */
    {
        static const uint8_t bad_0f[] = {0x0F, 0x04}; /* off-whitelist (ADR-0291 D6) */
        setup_seg(0x10100, bad_0f, sizeof bad_0f, 1);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(wl.n, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t lea_reg[] = {0x8D, 0xC0};
        setup_seg(0x10100, lea_reg, sizeof lea_reg, 1);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Stack out of range: EXEC_ERR_MEM_RANGE, full rollback, zero callbacks. */
    {
        static const uint8_t code[] = {0x0F, 0xA2};
        setup_seg_small(0x100, code, sizeof code);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.seg[0] = 0;
        g_cpu.seg[3] = 0xFFFF;
        g_cpu.gpr[EXEC_SP] = 0x0010;
        g_cpu.flags = 0x0341;
        g_mem[0x18] = 0x00;
        g_mem[0x19] = 0x30;
        g_mem[0x1A] = 0x00;
        g_mem[0x1B] = 0x20;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(wl.n, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK_I64(g_mem[0x18], 0x00);
    }
}

/* --- TC-480 / ADR-0287 Slice A: arithmetic, XCHG, MUL/DIV, #DE -------- */

static void phase5_arithmetic_flags_and_divide(void) {
    CHECK_I64(EXEC_ERR_DIVIDE, 9);
    CHECK_STR(exec_result_message(EXEC_ERR_DIVIDE), "divide error (no real-mode IVT delivery)");

    /* ADC with carry-in (SDM ADC): 0xffff + 0 + 1 = 0x10000 -> 0, CF=ZF=PF=AF=1. */
    {
        static const uint8_t code[] = {0xB8, 0xFF, 0xFF, 0xF9, 0x15, 0x00, 0x00};
        setup(0x100, code, sizeof code);
        for (int i = 0; i < 3; i++) {
            CHECK(exec_step(&g_cpu) == EXEC_OK);
        }
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF) | fl(EXEC_F_AF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* adc byte [bx], 5 (80 17 05): 0x0a + 5 + 1 = 0x10, AF=1 only. */
    {
        static const uint8_t code[] = {0x80, 0x17, 0x05};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x0A;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x10);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_AF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* adc ax, bx (11 D8): 0x7fff + 0 + 1 = 0x8000 -> OF=SF=AF=1. */
    {
        static const uint8_t code[] = {0x11, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x7FFF;
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x8000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
    }
    /* adc eax, 0x12345678 (15 78 56 34 12): 0xffffffff+imm+1 = 0x12345678, CF=1. */
    {
        static const uint8_t code[] = {0x15, 0x78, 0x56, 0x34, 0x12};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFULL;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
    }
    /* sbb ax, cx (19 C8): 0 - 0 - 1 = 0xffff -> CF=SF=AF=PF=1. */
    {
        static const uint8_t code[] = {0x19, 0xC8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFF);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
    }
    /* sbb byte [bx], 1 (80 1F 01): 0x10 - 1 - 1 = 0x0e, AF=1. */
    {
        static const uint8_t code[] = {0x80, 0x1F, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x10;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x0E);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_AF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* sbb r8, r9 (4D 19 C8): 5 - 2 - 1 = 2, all flags clear. */
    {
        static const uint8_t code[] = {0x4D, 0x19, 0xC8};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[8] = 5;
        g_cpu.gpr[9] = 2;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[8], 2);
        CHECK_I64(g_cpu.gpr[9], 2);
        CHECK_I64(g_cpu.flags, 0);
    }
    /* Group-1 /2 adc ax,1 (83 D0 01) and /3 sbb ax,1 (83 D8 01). */
    {
        static const uint8_t code[] = {0x83, 0xD0, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFF;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF));
    }
    {
        static const uint8_t code[] = {0x83, 0xD8, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFE);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF) | fl(EXEC_F_AF));
    }

    /* XCHG ax, bx (93): swaps, flags unchanged, cycle 1. */
    {
        static const uint8_t code[] = {0x93};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0x5678;
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x5678);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x1234);
        CHECK_I64(g_cpu.flags, 0x0341);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* xchg byte [bx], al (86 07) and xchg word [bx], cx (87 0F). */
    {
        static const uint8_t code[] = {0x86, 0x07};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1288;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x77;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x88);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1277);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0x87, 0x0F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0xABCD;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x12;
        g_mem[0x2001] = 0x34;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0xCD);
        CHECK_I64(g_mem[0x2001], 0xAB);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0x3412);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* 90+r with REX.B: 48 91 xchg rax, rcx; 41 90 xchg r8d, eax;
     * 49 90 xchg r8, rax; 48 90 stays NOP. */
    {
        static const uint8_t code[] = {0x48, 0x91};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1111111111111111ULL;
        g_cpu.gpr[EXEC_CX] = 0x2222222222222222ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x2222222222222222ULL);
        CHECK(g_cpu.gpr[EXEC_CX] == 0x1111111111111111ULL);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    {
        static const uint8_t code[] = {0x41, 0x90};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11111111ULL;
        g_cpu.gpr[8] = 0x22222222ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x22222222ULL);
        CHECK(g_cpu.gpr[8] == 0x11111111ULL);
    }
    {
        static const uint8_t code[] = {0x49, 0x90};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1111111111111111ULL;
        g_cpu.gpr[8] = 0x2222222222222222ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x2222222222222222ULL);
        CHECK(g_cpu.gpr[8] == 0x1111111111111111ULL);
    }
    {
        static const uint8_t code[] = {0x48, 0x90};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(g_cpu.ip, 0x102);
    }

    /* MUL bl (F6 E3): 0x10 * 0x20 = 0x0200, CF=OF=1, other flags unchanged. */
    {
        static const uint8_t code[] = {0xF6, 0xE3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0010;
        g_cpu.gpr[EXEC_BX] = 0x0020;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0200);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_ZF) |
                                   fl(EXEC_F_AF) | fl(EXEC_F_PF));
    }
    /* MUL bl small product: CF=OF=0. */
    {
        static const uint8_t code[] = {0xF6, 0xE3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 2;
        g_cpu.gpr[EXEC_BX] = 3;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 6);
        CHECK_I64(g_cpu.flags, 0);
    }
    /* IMUL bx (F7 EB): -2 * 3 = -6 -> DX:AX = ffff:fffa, CF=OF=0. */
    {
        static const uint8_t code[] = {0xF7, 0xEB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFE;
        g_cpu.gpr[EXEC_BX] = 3;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFA);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0xFFFF);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
    }
    /* IMUL bx overflow: 0x4000 * 4 = 0x10000 -> CF=OF=1. */
    {
        static const uint8_t code[] = {0xF7, 0xEB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x4000;
        g_cpu.gpr[EXEC_BX] = 4;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
    }
    /* 64-bit MUL/IMUL (48 F7 E3 / 48 F7 EB). */
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xE3};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFULL;
        g_cpu.gpr[EXEC_BX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFEULL);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
    }
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xEB};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFULL;
        g_cpu.gpr[EXEC_BX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFEULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0xFFFFFFFFFFFFFFFFULL);
        CHECK_I64(g_cpu.flags, 0);
    }

    /* DIV bx (F7 F3): 0x0001:0000 / 0x10 -> AX=0x1000, DX=0. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 1;
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 0x10;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1000);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF));
    }
    /* DIV bx remainder: 31 / 10 -> AX=3, DX=1. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 0x001F;
        g_cpu.gpr[EXEC_BX] = 10;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 3);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 1);
    }
    /* IDIV byte [bx] (F6 3F): -7 / 2 -> AL=0xfd, AH=0xff. */
    {
        static const uint8_t code[] = {0xF6, 0x3F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFF9;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFD);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    /* DIV bl (F6 F3): 256 / 2 -> AL=0x80, AH=0. */
    {
        static const uint8_t code[] = {0xF6, 0xF3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0100;
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0080);
    }
    /* 32-bit DIV ebx (F7 F3): 2^32 / 2 -> EAX=0x80000000. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 1;
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x80000000ULL);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
    }
    /* 64-bit DIV rbx (48 F7 F3): 2^64 / 2 -> RAX=0x8000000000000000. */
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xF3};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 1;
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x8000000000000000ULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0);
    }
    /* 64-bit IDIV rbx (48 F7 FB): -7 / 2 -> RAX=-3, RDX=-1. */
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xFB};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFFFFFFFFFULL;
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFF9ULL;
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFDULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0xFFFFFFFFFFFFFFFFULL);
    }
    /* 64-bit IDIV edge: 2^63 / -1 = -2^63 fits signed 64 bits. */
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xFB};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 0x8000000000000000ULL;
        g_cpu.gpr[EXEC_BX] = 0xFFFFFFFFFFFFFFFFULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x8000000000000000ULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0);
    }

    /* Flat #DE: divide-by-zero and quotient overflow leave state unchanged. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.flags = 0x0341;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 1;
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 1;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 8-bit DIV/IDIV quotient overflow. */
    {
        static const uint8_t code[] = {0xF6, 0xF3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0200;
        g_cpu.gpr[EXEC_BX] = 1;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0xF6, 0xFB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0081;
        g_cpu.gpr[EXEC_BX] = 0xFF;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 32-bit IDIV ebx overflow: INT64_MIN / -1 -> #DE (no UB). */
    {
        static const uint8_t code[] = {0xF7, 0xFB};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0x80000000ULL;
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 0xFFFFFFFFULL;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 64-bit quotient overflow: RDX=2, RBX=1; and 2^63 / 1. */
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xF3};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 2;
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 1;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xFB};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 0x8000000000000000ULL;
        g_cpu.gpr[EXEC_BX] = 1;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Memory operand bounds failure takes precedence over #DE. */
    {
        static const uint8_t code[] = {0xF7, 0x37};
        setup_flat_mem(16, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0xFFFF;
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Truncated DIV instruction reports TRUNCATED, not #DE. */
    {
        static const uint8_t code[] = {0xF7};
        setup(0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Segmented 16-bit #DE: vector-0 IVT frame, faulting IP, IF/TF cleared,
     * committed write callbacks, trap hook never consulted. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341;
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_DX] = 0;
        g_seg_mem[0x00] = 0x00; /* IVT[0].IP = 0x4000 */
        g_seg_mem[0x01] = 0x40;
        g_seg_mem[0x02] = 0x00; /* IVT[0].CS = 0x3000 */
        g_seg_mem[0x03] = 0x30;
        for (int i = 0; i < 6; i++) {
            g_seg_mem[0x2FFF2 + i] = 0xFF;
        }
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(tl.calls, 0);
        CHECK_I64(g_cpu.ip, 0x4000);
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 1);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41);
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
        CHECK_I64(wl.n, 6);
        if (wl.n >= 6) {
            CHECK_I64(wl.addr[0], 0x2FFF6);
            CHECK_I64(wl.new_b[0], 0x41);
            CHECK_I64(wl.addr[1], 0x2FFF7);
            CHECK_I64(wl.new_b[1], 0x03);
            CHECK_I64(wl.addr[2], 0x2FFF4);
            CHECK_I64(wl.new_b[2], 0x00);
            CHECK_I64(wl.addr[3], 0x2FFF5);
            CHECK_I64(wl.new_b[3], 0x10);
            CHECK_I64(wl.addr[4], 0x2FFF2);
            CHECK_I64(wl.new_b[4], 0x00);
            CHECK_I64(wl.addr[5], 0x2FFF3);
            CHECK_I64(wl.new_b[5], 0x01);
        }
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(g_cpu.step_data_bytes, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    /* Segmented #DE ignores IF=0 (fault, not a maskable interrupt). */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = fl(EXEC_F_CF);
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_DX] = 0;
        g_seg_mem[0x00] = 0x00;
        g_seg_mem[0x01] = 0x40;
        g_seg_mem[0x02] = 0x00;
        g_seg_mem[0x03] = 0x30;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.ip, 0x4000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(g_seg_mem[0x2FFF6], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF7], 0x00);
    }
    /* Segmented #DE stack bounds failure: rollback, zero callbacks. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup_seg_small(0x100, code, sizeof code);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.seg[0] = 0;
        g_cpu.seg[3] = 0xFFFF;
        g_cpu.gpr[EXEC_SP] = 0x0010;
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.flags = 0x0341;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(wl.n, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Flat 32-bit and 64-bit #DE return EXEC_ERR_DIVIDE with zero change. */
    {
        static const uint8_t code[] = {0xF7, 0xF3};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.flags = 0x0341;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0x48, 0xF7, 0xF3};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.gpr[EXEC_DX] = 0;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.flags = 0x0341;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* 98/99: CBW/CWD, CWDE/CDQ, CDQE/CQO, flags unchanged. */
    {
        static const uint8_t code[] = {0x98};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1280;
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFF80);
        CHECK_I64(g_cpu.flags, 0x0341);
    }
    {
        static const uint8_t code[] = {0x99};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0xFFFF);
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x7FFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
    }
    {
        static const uint8_t code[] = {0x98};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12348000ULL;
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFF8000ULL);
        CHECK_I64(g_cpu.flags, 0x0341);
    }
    {
        static const uint8_t code[] = {0x99};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x80000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0xFFFFFFFFULL);
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x7FFFFFFFULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
    }
    {
        static const uint8_t code[] = {0x48, 0x98};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x80000000ULL;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFF80000000ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
    }
    {
        static const uint8_t code[] = {0x48, 0x99};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000000000000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_DX] == 0xFFFFFFFFFFFFFFFFULL);
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x7FFFFFFFFFFFFFFFULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_DX] == 0);
    }
    /* 64-bit mode without REX.W: 98/99 are CWDE/CDQ; with 66: CBW/CWD. */
    {
        static const uint8_t code[] = {0x98};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12348000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFF8000ULL);
    }
    {
        static const uint8_t code[] = {0x66, 0x98};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0080;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFF80);
    }

    /* CLC/STC/CMC change CF only. */
    {
        static const uint8_t code[] = {0xF9, 0xF8, 0xF5, 0xF5};
        setup(0x100, code, sizeof code);
        g_cpu.flags = (uint16_t)(fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF) | fl(EXEC_F_AF));
        uint16_t base = (uint16_t)g_cpu.flags;
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* STC */
        CHECK_I64(g_cpu.flags, base | fl(EXEC_F_CF));
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* CLC */
        CHECK_I64(g_cpu.flags, base);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* CMC 0 -> 1 */
        CHECK_I64(g_cpu.flags, base | fl(EXEC_F_CF));
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* CMC 1 -> 0 */
        CHECK_I64(g_cpu.flags, base);
        CHECK_I64(exec_cycle_count(&g_cpu), 4);
    }
    /* Group-1 and F6/F7 with REX.R (reg > 7) remain unsupported. */
    {
        static const uint8_t code[] = {0x44, 0x80, 0xC0, 0x01};
        setup_bits(64, 0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0x44, 0xF6, 0xC0};
        setup_bits(64, 0x100, code, sizeof code);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

/* --- TC-480 / ADR-0287 Slice B: rotates --------------------------------- */

static void phase5_rotates(void) {
    /* rol al, 1 (D0 C0): 0x80 -> 0x01, CF=1, OF=1, SF/ZF/AF/PF unchanged. */
    {
        static const uint8_t code[] = {0xD0, 0xC0};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1280;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1201);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_AF) | fl(EXEC_F_PF) |
                                   fl(EXEC_F_CF) | fl(EXEC_F_OF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* ror bx, cl (D3 CB): count 1 and count 2 (OF only for count 1). */
    {
        static const uint8_t code[] = {0xD3, 0xCB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x0001;
        g_cpu.gpr[EXEC_CX] = 1;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x8000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x0001;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x4000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF));
    }
    /* rcl byte [bx], 3 (C0 17 03): 0x80 with CF=0 -> 0x02, CF=0, others unchanged. */
    {
        static const uint8_t code[] = {0xC0, 0x17, 0x03};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x80;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_ZF) | fl(EXEC_F_AF) |
                                 fl(EXEC_F_PF));
        uint16_t base = (uint16_t)g_cpu.flags;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x02);
        CHECK_I64(g_cpu.flags, base);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* rcr eax, 1 (D1 D8) in 32-bit mode. */
    {
        static const uint8_t code[] = {0xD1, 0xD8};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x80000000ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF));
    }
    /* rol rax, 1 (48 D1 C0) and rcr rax, cl (48 D3 D8). */
    {
        static const uint8_t code[] = {0x48, 0xD1, 0xC0};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000000000000000ULL;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
    }
    {
        static const uint8_t code[] = {0x48, 0xD3, 0xD8};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000000000000000ULL;
        g_cpu.gpr[EXEC_CX] = 1;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x4000000000000000ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF));
    }
    /* Masked count 0 still accesses memory (read only) and leaves flags/value. */
    {
        static const uint8_t code[] = {0xC0, 0x0F, 0x20}; /* ror byte [bx], 32 */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x55;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x55);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF));
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* RCL/RCR reduce modulo (operand size + 1) before testing count == 0/1. */
    {
        static const uint8_t code[] = {0xC0, 0x17, 0x09}; /* rcl byte [bx], 9 */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x55;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x55);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    {
        static const uint8_t code[] = {0xC0, 0x17, 0x0A}; /* rcl byte [bx], 10 */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x80;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x00);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* 64-bit count masks to 6 bits: CL=64 is a no-op, CL=65 rotates by 1. */
    {
        static const uint8_t code[] = {0x48, 0xD3, 0xC0}; /* rol rax, cl */
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_CX] = 64;
        g_cpu.flags = fl(EXEC_F_SF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF));

        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000000000000000ULL;
        g_cpu.gpr[EXEC_CX] = 65;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));
    }
    /* /6, REX.R and truncated immediate remain unsupported/truncated. */
    {
        static const uint8_t bad[][3] = {
            {0xC0, 0xF0, 0x01}, /* /6 imm */
            {0xD0, 0xF0},       /* /6 count 1 */
            {0xD2, 0xF0}        /* /6 CL */
        };
        static const size_t lens[] = {3, 2, 2};
        for (size_t i = 0; i < 3; i++) {
            setup(0x100, bad[i], lens[i]);
            g_cpu.gpr[EXEC_AX] = 0x1234;
            g_cpu.flags = fl(EXEC_F_CF);
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
        static const uint8_t rex_r[] = {0x44, 0xD3, 0xC0};
        setup_bits(64, 0x100, rex_r, sizeof rex_r);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        static const uint8_t trunc[] = {0xC0, 0xC0};
        setup(0x100, trunc, sizeof trunc);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

/* --- TC-480 / ADR-0287 Slice C: string ops, REP, DF --------------------- */

static void phase5_strings_rep_and_df(void) {
    CHECK_I64(EXEC_STEP_WRITE_CAP, 4096);

    /* CLD/STD toggle DF only. */
    {
        static const uint8_t code[] = {0xFC, 0xFD};
        setup(0x100, code, sizeof code);
        g_cpu.flags = 0xFFFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0xFBFF);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0xFFFF);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    /* MOVSB without REP executes once regardless of CX and leaves CX/flags. */
    {
        static const uint8_t code[] = {0xA4};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 5;
        g_cpu.flags = fl(EXEC_F_ZF);
        g_mem[0x2000] = 0xAA;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x3000], 0xAA);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2001);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3001);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 5);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
    }
    /* MOVSB with DF=1 decrements SI/DI. */
    {
        static const uint8_t code[] = {0xA4};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.flags = fl(EXEC_F_DF);
        g_mem[0x2000] = 0xBB;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x3000], 0xBB);
        CHECK_I64(g_mem[0x2FFF], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x1FFF);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x2FFF);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* MOVSW and REP MOVSW. */
    {
        static const uint8_t code[] = {0xA5};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_mem[0x2000] = 0x34;
        g_mem[0x2001] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x3000], 0x34);
        CHECK_I64(g_mem[0x3001], 0x12);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2002);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3002);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    {
        static const uint8_t code[] = {0xF3, 0xA5};
        setup(0x100, code, sizeof code);
        for (int i = 0; i < 6; i++) {
            g_mem[0x2000 + i] = (uint8_t)(i + 1);
        }
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.flags = fl(EXEC_F_SF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        for (int i = 0; i < 6; i++) {
            CHECK_I64(g_mem[0x3000 + i], i + 1);
        }
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2006);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3006);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF));
        CHECK_I64(exec_cycle_count(&g_cpu), 13);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
    }
    /* REP with CX=0: no memory access, flags unchanged, one instruction. */
    {
        static const uint8_t code[] = {0xF3, 0xA4};
        setup(0x100, code, sizeof code);
        g_mem[0x2000] = 0xAA;
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x3000], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3000);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
    }
    /* REP STOSW: 5 words. */
    {
        static const uint8_t code[] = {0xF3, 0xAB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0720;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 5;
        g_cpu.flags = fl(EXEC_F_SF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        for (int i = 0; i < 5; i++) {
            CHECK_I64(g_mem[0x3000 + i * 2], 0x20);
            CHECK_I64(g_mem[0x3001 + i * 2], 0x07);
        }
        CHECK_I64(g_mem[0x300A], 0);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x300A);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF));
        CHECK_I64(exec_cycle_count(&g_cpu), 11);
    }
    /* VGA text clear: segmented 16-bit rep stosw to ES=0xB800, 4000 bytes. */
    {
        static const uint8_t code[] = {0xF3, 0xAB};
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[2] = 0xB800; /* ES */
        g_cpu.gpr[EXEC_AX] = 0x0720;
        g_cpu.gpr[EXEC_DI] = 0;
        g_cpu.gpr[EXEC_CX] = 2000;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0xB8000], 0x20);
        CHECK_I64(g_seg_mem[0xB8001], 0x07);
        CHECK_I64(g_seg_mem[0xB8F9E], 0x20);
        CHECK_I64(g_seg_mem[0xB8F9F], 0x07);
        CHECK_I64(g_seg_mem[0xB8FA0], 0);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x0FA0);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(exec_cycle_count(&g_cpu), 4001);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
    }
    /* Write log capacity 4096: exact fit succeeds, 4097 fails with rollback. */
    {
        static const uint8_t code[] = {0xF3, 0xAA}; /* rep stosb */
        setup_flat_mem(32, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x5A;
        g_cpu.gpr[EXEC_DI] = 0x1000;
        g_cpu.gpr[EXEC_CX] = 4096;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x1000], 0x5A);
        CHECK_I64(g_mem[0x1FFF], 0x5A);
        CHECK_I64(g_mem[0x2000], 0);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 4097);
    }
    {
        static const uint8_t code[] = {0xF3, 0xAA}; /* rep stosb */
        setup_flat_mem(32, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x5A;
        g_cpu.gpr[EXEC_DI] = 0x1000;
        g_cpu.gpr[EXEC_CX] = 4097;
        g_cpu.flags = fl(EXEC_F_CF);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(g_mem[0x1000], 0);
        CHECK_I64(g_mem[0x1FFF], 0);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x1000);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 4097);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x5A);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(wl.n, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    /* REP MOVSB source and destination bounds failures roll back fully. */
    {
        static const uint8_t code[] = {0xF3, 0xA4};
        setup_flat_mem(32, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0xFFFE;
        g_cpu.gpr[EXEC_DI] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 4;
        g_mem[0xFFFE] = 0x11;
        g_mem[0xFFFF] = 0x22;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(g_mem[0x2000], 0);
        CHECK_I64(g_mem[0x2001], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0xFFFE);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 4);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(wl.n, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    {
        static const uint8_t code[] = {0xF3, 0xA4};
        setup_flat_mem(32, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0xFFFE;
        g_cpu.gpr[EXEC_CX] = 4;
        g_mem[0x2000] = 1;
        g_mem[0x2001] = 2;
        g_mem[0x2002] = 3;
        g_mem[0x2003] = 4;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(g_mem[0xFFFE], 0);
        CHECK_I64(g_mem[0xFFFF], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0xFFFE);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 4);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK_I64(wl.n, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    /* CMPS non-REP and REPE CMPSB (stops on mismatch, leaves CX remainder). */
    {
        static const uint8_t code[] = {0xA6};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_mem[0x2000] = 5;
        g_mem[0x3000] = 5;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2001);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3001);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0xF3, 0xA6};
        static const uint8_t src[] = {1, 2, 3, 9};
        static const uint8_t dst[] = {1, 2, 4, 9};
        setup(0x100, code, sizeof code);
        for (int i = 0; i < 4; i++) {
            g_mem[0x2000 + i] = src[i];
            g_mem[0x3000 + i] = dst[i];
        }
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 4;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2003);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3003);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 7);
    }
    /* REPNE SCASB and REP SCASB. */
    {
        static const uint8_t code[] = {0xF2, 0xAE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x20;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 4;
        g_mem[0x3000] = 0x41;
        g_mem[0x3001] = 0x42;
        g_mem[0x3002] = 0x20;
        g_mem[0x3003] = 0x00;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3003);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 4);
    }
    {
        static const uint8_t code[] = {0xF3, 0xAE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x20;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 4;
        g_mem[0x3000] = 0x20;
        g_mem[0x3001] = 0x20;
        g_mem[0x3002] = 0x21;
        g_mem[0x3003] = 0x20;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3003);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 4);
    }
    /* LODSB and REP LODSB. */
    {
        static const uint8_t code[] = {0xAC};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 0x1200;
        g_cpu.flags = fl(EXEC_F_ZF);
        g_mem[0x2000] = 0x77;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1277);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2001);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    {
        static const uint8_t code[] = {0xF3, 0xAC};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 2;
        g_mem[0x2000] = 0x11;
        g_mem[0x2001] = 0x22;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x22);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2002);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* STOSW non-REP. */
    {
        static const uint8_t code[] = {0xAB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x3000], 0x34);
        CHECK_I64(g_mem[0x3001], 0x12);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3002);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* 64-bit qword forms. */
    {
        static const uint8_t code[] = {0x48, 0xA5}; /* movsq */
        setup_bits(64, 0x100, code, sizeof code);
        for (int i = 0; i < 8; i++) {
            g_mem[0x2000 + i] = (uint8_t)(i + 1);
        }
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        for (int i = 0; i < 8; i++) {
            CHECK_I64(g_mem[0x3000 + i], i + 1);
        }
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2008);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3008);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    {
        static const uint8_t code[] = {0xF3, 0x48, 0xA5}; /* rep movsq */
        setup_bits(64, 0x100, code, sizeof code);
        for (int i = 0; i < 16; i++) {
            g_mem[0x2000 + i] = (uint8_t)(i + 1);
        }
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        for (int i = 0; i < 16; i++) {
            CHECK_I64(g_mem[0x3000 + i], i + 1);
        }
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2010);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3010);
        CHECK_I64(exec_cycle_count(&g_cpu), 33);
    }
    {
        static const uint8_t code[] = {0xF3, 0x48, 0xA7}; /* repe cmpsq */
        setup_bits(64, 0x100, code, sizeof code);
        for (int i = 0; i < 16; i++) {
            g_mem[0x2000 + i] = (uint8_t)(i + 1);
            g_mem[0x3000 + i] = (uint8_t)(i + 1);
        }
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2010);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3010);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 33);
    }
    {
        static const uint8_t code[] = {0xF2, 0x48, 0xAF}; /* repne scasq */
        setup_bits(64, 0x100, code, sizeof code);
        g_mem[0x3000] = 0x11;
        g_mem[0x3008] = 0x55;
        g_mem[0x3010] = 0x99;
        g_cpu.gpr[EXEC_AX] = 0x55;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3010);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    {
        static const uint8_t code[] = {0xF3, 0x48, 0xAB}; /* rep stosq */
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0102030405060708ULL;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        for (int k = 0; k < 2; k++) {
            CHECK_I64(g_mem[0x3000 + k * 8 + 0], 0x08);
            CHECK_I64(g_mem[0x3000 + k * 8 + 7], 0x01);
        }
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3010);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    /* 32-bit REP MOVSD. */
    {
        static const uint8_t code[] = {0xF3, 0xA5};
        setup_bits(32, 0x100, code, sizeof code);
        for (int i = 0; i < 8; i++) {
            g_mem[0x2000 + i] = (uint8_t)(i + 1);
        }
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        for (int i = 0; i < 8; i++) {
            CHECK_I64(g_mem[0x3000 + i], i + 1);
        }
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2008);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3008);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    /* Segmented 16-bit source override SS: and REP parsing. */
    {
        static const uint8_t code[] = {0x36, 0xA4}; /* ss: movsb */
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] = 0x3000; /* DS */
        g_cpu.seg[2] = 0x4000; /* ES */
        g_cpu.seg[3] = 0x5000; /* SS */
        g_cpu.gpr[EXEC_SI] = 0x10;
        g_cpu.gpr[EXEC_DI] = 0x20;
        g_cpu.gpr[EXEC_CX] = 1;
        g_seg_mem[0x50010] = 0xAB;
        g_seg_mem[0x30010] = 0xCD;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0x40020], 0xAB);
        CHECK_I64(g_seg_mem[0x40021], 0);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x11);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x21);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0xF3, 0xA5}; /* rep movsw */
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] = 0x3000;
        g_cpu.seg[2] = 0x4000;
        g_cpu.gpr[EXEC_SI] = 0x10;
        g_cpu.gpr[EXEC_DI] = 0x20;
        g_cpu.gpr[EXEC_CX] = 2;
        g_seg_mem[0x30010] = 0x11;
        g_seg_mem[0x30011] = 0x22;
        g_seg_mem[0x30012] = 0x33;
        g_seg_mem[0x30013] = 0x44;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0x40020], 0x11);
        CHECK_I64(g_seg_mem[0x40021], 0x22);
        CHECK_I64(g_seg_mem[0x40022], 0x33);
        CHECK_I64(g_seg_mem[0x40023], 0x44);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x14);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x24);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 9);
    }
    {
        static const uint8_t code[] = {0xF2, 0xA6}; /* repne cmpsb */
        setup_seg(0x100, code, sizeof code, 1);
        g_cpu.seg[1] = 0x3000;
        g_cpu.seg[2] = 0x4000;
        g_cpu.gpr[EXEC_SI] = 0x10;
        g_cpu.gpr[EXEC_DI] = 0x20;
        g_cpu.gpr[EXEC_CX] = 2;
        g_seg_mem[0x30010] = 5;
        g_seg_mem[0x30011] = 9;
        g_seg_mem[0x40020] = 5;
        g_seg_mem[0x40021] = 9;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x11);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x21);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* Multiple REP prefixes: last one wins (F3 F2 -> REPNE). */
    {
        static const uint8_t code[] = {0xF3, 0xF2, 0xA6};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 2;
        g_mem[0x2000] = 5;
        g_mem[0x3000] = 5;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 0x2001);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 0x3001);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* REP write callbacks per changed byte, in order. */
    {
        static const uint8_t code[] = {0xF3, 0xA4};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_DI] = 0x3000;
        g_cpu.gpr[EXEC_CX] = 2;
        g_mem[0x2000] = 0x11;
        g_mem[0x2001] = 0x22;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(wl.n, 2);
        if (wl.n >= 2) {
            CHECK_I64(wl.addr[0], 0x3000);
            CHECK_I64(wl.old_b[0], 0);
            CHECK_I64(wl.new_b[0], 0x11);
            CHECK_I64(wl.addr[1], 0x3001);
            CHECK_I64(wl.old_b[1], 0);
            CHECK_I64(wl.new_b[1], 0x22);
        }
    }
    /* REP prefix on non-string opcodes, and LOCK, stay unsupported. */
    {
        static const uint8_t bad16[][2] = {
            {0xF2, 0x90}, /* repne nop (ADR-0291 D6: F3 90 is PAUSE) */
            {0xF3, 0xC3}  /* rep ret */
        };
        for (size_t i = 0; i < 2; i++) {
            setup(0x100, bad16[i], 2);
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
        static const uint8_t rep32[] = {0xF2, 0x90};
        setup_bits(32, 0x100, rep32, sizeof rep32);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        static const uint8_t lock32[] = {0xF0, 0x90};
        setup_bits(32, 0x100, lock32, sizeof lock32);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        static const uint8_t rep64[] = {0xF3, 0xC3}; /* rep ret (ADR-0291 D6) */
        setup_bits(64, 0x100, rep64, sizeof rep64);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

/* --- TC-480 / ADR-0287 Slice D: LOOPcc, JCXZ, RET imm16 ---------------- */

static void phase5_loops_and_ret_imm(void) {
    /* LOOP rel8 (E2 FE): CX counts down without touching flags. */
    {
        static const uint8_t code[] = {0xE2, 0xFE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_ZF) | fl(EXEC_F_CF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 2);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_CF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
        CHECK_I64(exec_insn_count(&g_cpu), 3);
    }
    /* LOOP with CX=0 wraps to 0xffff (non-zero) and branches. */
    {
        static const uint8_t code[] = {0xE2, 0xFE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0xFFFF);
        CHECK_I64(g_cpu.ip, 0x100);
    }
    /* LOOPE (E1 FE) and LOOPNE (E0 FE). */
    {
        static const uint8_t code[] = {0xE1, 0xFE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.ip, 0x100);
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.flags, 0);
    }
    {
        static const uint8_t code[] = {0xE0, 0xFE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.ip, 0x100);
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
    }
    /* 32-bit and 64-bit LOOP use ECX / RCX. */
    {
        static const uint8_t code[] = {0xE2, 0xFE};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 1;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0x102);

        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0x00010000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0xFFFF);
        CHECK_I64(g_cpu.ip, 0x100);
    }
    {
        static const uint8_t code[] = {0xE2, 0xFE};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    /* 16-bit IP wraps around 0xffff on branch target and sequential fetch. */
    {
        static const uint8_t code[] = {0xE2, 0xFE};
        setup(0xFFFE, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
        CHECK_I64(g_cpu.ip, 0xFFFE);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.ip, 0);
    }
    /* JCXZ/JECXZ/JRCXZ branch on the mode-width counter without modifying it. */
    {
        static const uint8_t code[] = {0xE3, 0xFE};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 1;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 1);
    }
    {
        static const uint8_t code[] = {0xE3, 0xFE};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0x00010000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x102);

        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x100);
    }
    {
        static const uint8_t code[] = {0xE3, 0xFE};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0x100000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x102);

        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x100);
    }
    /* RET imm16 (C2): 16-bit, 32-bit and 64-bit stack widths. */
    {
        static const uint8_t code[] = {0xC2, 0x04, 0x00};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_mem[0xFFF8] = 0x34;
        g_mem[0xFFF9] = 0x12;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x1234);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    {
        static const uint8_t code[] = {0xC2, 0x04, 0x00};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0x2000;
        g_mem[0x2000] = 0x78;
        g_mem[0x2001] = 0x56;
        g_mem[0x2002] = 0x34;
        g_mem[0x2003] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x12345678ULL);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x2008);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    {
        static const uint8_t code[] = {0xC2, 0x08, 0x00};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0x2000;
        g_mem[0x2000] = 0xF0;
        g_mem[0x2001] = 0xDE;
        g_mem[0x2002] = 0xBC;
        g_mem[0x2003] = 0x9A;
        g_mem[0x2004] = 0x78;
        g_mem[0x2005] = 0x56;
        g_mem[0x2006] = 0x34;
        g_mem[0x2007] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x123456789ABCDEF0ULL);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x2010);
        CHECK_I64(exec_cycle_count(&g_cpu), 9);
    }
    /* Truncated LOOPcc/JCXZ/RET imm16 and unsupported RETF leave state alone. */
    {
        static const uint8_t bad[][3] = {
            {0xE2},            /* loop rel8 without displacement */
            {0xE3},            /* jcxz rel8 without displacement */
            {0xC2, 0x04},      /* ret imm16 truncated */
            {0xCB},            /* retf */
            {0xCA, 0x04, 0x00} /* retf imm16 */
        };
        static const size_t lens[] = {1, 1, 2, 1, 3};
        static const ExecResult want[] = {EXEC_ERR_TRUNCATED, EXEC_ERR_TRUNCATED,
                                          EXEC_ERR_TRUNCATED, EXEC_ERR_UNSUPPORTED,
                                          EXEC_ERR_UNSUPPORTED};
        for (size_t i = 0; i < 5; i++) {
            setup(0x100, bad[i], lens[i]);
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == want[i]);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
    }
}

static void phase6_baseline_extras(void) {
    /* LAHF (9F) / SAHF (9E) / XLATB (D7): SDM Vol.2 pages; NASM 3.02 bytes
     * 9f/9e/d7, 26 d7 (es xlatb). */

    /* lahf: AH = SF:ZF:0:AF:0:PF:1:CF. Flags CF|PF|AF|ZF|SF set (0x00D5) ->
     * AH = 0b11010111 = 0xD7; AL stays 0x34; flags unchanged. */
    {
        static const uint8_t code[] = {0x9F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) |
                                 fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xD734);
        CHECK_I64(g_cpu.flags,
                  fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_SF));
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* lahf with all flags clear -> AH = 0x02 (bit 1 fixed to 1). */
    {
        static const uint8_t code[] = {0x9F};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0234);
        CHECK_I64(g_cpu.flags, 0);
    }
    /* 64-bit LAHF is baseline: AH = 0x02 with flags clear. */
    {
        static const uint8_t code[] = {0x9F};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0234);
        CHECK_I64(g_cpu.ip, 0x101);
    }

    /* sahf: SF/ZF/AF/PF/CF from AH[7,6,4,2,0]; OF/TF/IF/DF untouched.
     * AH = 0xD7 loads CF|PF|AF|ZF|SF; initial 0x0D00 keeps OF/TF/IF/DF. */
    {
        static const uint8_t code[] = {0x9E};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xD700;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_TF) | fl(EXEC_F_IF) | fl(EXEC_F_DF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_TF) | fl(EXEC_F_IF) | fl(EXEC_F_DF) |
                                   fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) |
                                   fl(EXEC_F_SF));
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* sahf with AH = 0x02 clears the five flags and keeps OF/TF/IF/DF. */
    {
        static const uint8_t code[] = {0x9E};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0200;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_TF) | fl(EXEC_F_IF) | fl(EXEC_F_DF) |
                                 fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) |
                                 fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_TF) | fl(EXEC_F_IF) | fl(EXEC_F_DF));
    }

    /* xlatb 16-bit: AL = [DS:BX + AL], one data byte, flags unchanged. */
    {
        static const uint8_t code[] = {0xD7};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1205; /* AH=0x12, AL=5 */
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2005] = 0xAB;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12AB);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x2000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    /* xlatb 16-bit wraps the offset at 16 bits: (0xFFFE + 5) & 0xFFFF = 3. */
    {
        static const uint8_t code[] = {0xD7};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0005;
        g_cpu.gpr[EXEC_BX] = 0xFFFE;
        g_mem[0x0003] = 0x77;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0077);
    }
    /* xlatb 32-bit uses EBX and the full 32-bit offset. */
    {
        static const uint8_t code[] = {0xD7};
        static uint8_t flat[0x40000];
        setup_flat_mem(32, 0x100, flat, sizeof flat, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x01;
        g_cpu.gpr[EXEC_BX] = 0x00020000;
        flat[0x20001] = 0x5A;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x5A);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    /* xlatb 64-bit uses RBX. */
    {
        static const uint8_t code[] = {0xD7};
        static uint8_t flat[0x40000];
        setup_flat_mem(64, 0x100, flat, sizeof flat, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x02;
        g_cpu.gpr[EXEC_BX] = 0x20000;
        flat[0x20002] = 0x3C;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x3C);
    }
    /* Segmented 16-bit: default DS, `26 d7` (es xlatb) selects ES. */
    {
        static const uint8_t code_ds[] = {0xD7};
        setup_seg(0x10100, code_ds, sizeof code_ds, 1);
        g_cpu.seg[0] /* CS */ = 0x1000;
        g_cpu.seg[1] /* DS */ = 0x2000;
        g_cpu.seg[2] /* ES */ = 0x3000;
        g_cpu.gpr[EXEC_AX] = 0x02;
        g_cpu.gpr[EXEC_BX] = 0x0010;
        g_seg_mem[0x20012] = 0x11;
        g_seg_mem[0x30012] = 0x99;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11);

        static const uint8_t code_es[] = {0x26, 0xD7};
        setup_seg(0x10100, code_es, sizeof code_es, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[1] = 0x2000;
        g_cpu.seg[2] = 0x3000;
        g_cpu.gpr[EXEC_AX] = 0x02;
        g_cpu.gpr[EXEC_BX] = 0x0010;
        g_seg_mem[0x20012] = 0x11;
        g_seg_mem[0x30012] = 0x99;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x99);
        CHECK_I64(g_cpu.ip, 0x102); /* org 0x10100 -> 16-bit IP 0x0100 + 2 */
    }
    /* Out-of-range XLAT read returns EXEC_ERR_MEM_RANGE with zero state change. */
    {
        static const uint8_t code[] = {0xD7};
        static uint8_t flat[0x10000];
        setup_flat_mem(32, 0x100, flat, sizeof flat, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x00;
        g_cpu.gpr[EXEC_BX] = 0x00020000;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x00);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x00020000);
        CHECK_I64(g_cpu.ip, 0x100);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
    }
}

static void phase6_186_386_forms(void) {
    /* PUSHA (60) / POPA (61) / PUSH imm (68/6A) / ENTER (C8) / LEAVE (C9) /
     * IMUL r,r/m (0F AF) / IMUL r,r/m,imm (69/6B) / MOVZX/MOVSX (0F B6/B7/BE/BF):
     * SDM Vol.2 pages; NASM 3.02 bytes verified 2026-12-29. */

    /* 16-bit PUSHA: AX,CX,DX,BX,original SP,BP,SI,DI pushed in order;
     * SP = 0xFFFE - 16 = 0xFFEE; 8 slots = 16 data bytes, cycle 1 + 16 = 17. */
    {
        static const uint8_t code[] = {0x60};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.gpr[EXEC_DX] = 3;
        g_cpu.gpr[EXEC_BX] = 4;
        g_cpu.gpr[EXEC_BP] = 6;
        g_cpu.gpr[EXEC_SI] = 7;
        g_cpu.gpr[EXEC_DI] = 8;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFEE);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 1);
        CHECK_I64(g_mem[0xFFFA] | (g_mem[0xFFFB] << 8), 2);
        CHECK_I64(g_mem[0xFFF8] | (g_mem[0xFFF9] << 8), 3);
        CHECK_I64(g_mem[0xFFF6] | (g_mem[0xFFF7] << 8), 4);
        CHECK_I64(g_mem[0xFFF4] | (g_mem[0xFFF5] << 8), 0xFFFE); /* original SP */
        CHECK_I64(g_mem[0xFFF2] | (g_mem[0xFFF3] << 8), 6);
        CHECK_I64(g_mem[0xFFF0] | (g_mem[0xFFF1] << 8), 7);
        CHECK_I64(g_mem[0xFFEE] | (g_mem[0xFFEF] << 8), 8);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    /* 16-bit POPA: reverse order, discards the SP slot, SP = 0xFFFE. */
    {
        static const uint8_t code[] = {0x61};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0xFFEE;
        g_mem[0xFFEE] = 8;
        g_mem[0xFFF0] = 7;
        g_mem[0xFFF2] = 6;
        g_mem[0xFFF4] = 0x34; /* discarded SP slot */
        g_mem[0xFFF5] = 0x12;
        g_mem[0xFFF6] = 4;
        g_mem[0xFFF8] = 3;
        g_mem[0xFFFA] = 2;
        g_mem[0xFFFC] = 1;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 1);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 2);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 3);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 4);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 6);
        CHECK_I64(g_cpu.gpr[EXEC_SI], 7);
        CHECK_I64(g_cpu.gpr[EXEC_DI], 8);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    /* 32-bit PUSHA with 66 prefix: 16-bit operands in 2-byte slots (8 x 2 = 16). */
    {
        static const uint8_t code[] = {0x66, 0x60};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0x0000FFFE;
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_CX] = 0x5678;
        g_cpu.gpr[EXEC_DX] = 0x9ABC;
        g_cpu.gpr[EXEC_BX] = 0xDEF0;
        g_cpu.gpr[EXEC_BP] = 0x1111;
        g_cpu.gpr[EXEC_SI] = 0x2222;
        g_cpu.gpr[EXEC_DI] = 0x3333;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x0000FFEE);
        CHECK_I64(g_mem[0xFFEE] | (g_mem[0xFFEF] << 8), 0x3333);
        CHECK_I64(g_mem[0xFFF4] | (g_mem[0xFFF5] << 8), 0xFFFE); /* original SP */
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0x1234);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    /* PUSHA/POPA are invalid in 64-bit mode: EXEC_ERR_UNSUPPORTED, no change. */
    {
        static const uint8_t code60[] = {0x60};
        static const uint8_t code61[] = {0x61};
        setup_bits(64, 0x100, code60, sizeof code60);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFFFFFFFFF8ULL);
        CHECK_I64(g_cpu.ip, 0x100);
        setup_bits(64, 0x100, code61, sizeof code61);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK_I64(g_cpu.ip, 0x100);
    }

    /* push byte 0x7f (6A 7F) 16-bit: sign-extended to 0x007f. */
    {
        static const uint8_t code[] = {0x6A, 0x7F};
        setup(0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0x007F);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    /* push byte 0x80 (6A 80) 16-bit: sign-extended to 0xFF80. */
    {
        static const uint8_t code[] = {0x6A, 0x80};
        setup(0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0xFF80);
    }
    /* push word 0x1234 (68 34 12) 16-bit. */
    {
        static const uint8_t code[] = {0x68, 0x34, 0x12};
        setup(0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFC);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0x1234);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* push dword 0x12345678 (68 78 56 34 12) 32-bit. */
    {
        static const uint8_t code[] = {0x68, 0x78, 0x56, 0x34, 0x12};
        setup_bits(32, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFF8ULL);
        CHECK_I64(g_mem[0xFFF8], 0x78);
        CHECK_I64(g_mem[0xFFF9], 0x56);
        CHECK_I64(g_mem[0xFFFA], 0x34);
        CHECK_I64(g_mem[0xFFFB], 0x12);
        CHECK_I64(g_cpu.ip, 0x105);
    }
    /* push imm32 in 64-bit mode pushes an 8-byte sign-extended slot. */
    {
        static const uint8_t code[] = {0x68, 0x78, 0x56, 0x34, 0x12};
        setup_bits(64, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFFFFFFFFF0ULL);
        CHECK_I64(g_mem[0xFFF0], 0x78);
        CHECK_I64(g_mem[0xFFF3], 0x12);
        CHECK_I64(g_mem[0xFFF4], 0x00);
        CHECK_I64(g_mem[0xFFF7], 0x00);
        CHECK_I64(g_cpu.ip, 0x105);
    }
    /* push byte -1 (6A FF) in 64-bit mode sign-extends to 0xFFFF...FFFF. */
    {
        static const uint8_t code[] = {0x6A, 0xFF};
        setup_bits(64, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFFFFFFFFF0ULL);
        for (int i = 0; i < 8; i++) {
            CHECK_I64(g_mem[0xFFF0 + i], 0xFF);
        }
    }
    /* 32-bit 66 6A 7F: 16-bit immediate and 2-byte slot. */
    {
        static const uint8_t code[] = {0x66, 0x6A, 0x7F};
        setup_bits(32, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFAULL);
        CHECK_I64(g_mem[0xFFFA] | (g_mem[0xFFFB] << 8), 0x007F);
        CHECK_I64(g_cpu.ip, 0x103);
    }

    /* enter 0x10, 0 (C8 10 00 00) 16-bit: push BP, BP = frame_temp, SP -= 0x10. */
    {
        static const uint8_t code[] = {0xC8, 0x10, 0x00, 0x00};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0x0010;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0xFFFC);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFEC);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0x0010);
        CHECK_I64(g_cpu.ip, 0x104);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* enter 4, 1 (C8 04 00 01): level 1 pushes frame_temp after the BP push. */
    {
        static const uint8_t code[] = {0xC8, 0x04, 0x00, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0x1000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0xFFFC);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF6);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0x1000);
        CHECK_I64(g_mem[0xFFFA] | (g_mem[0xFFFB] << 8), 0xFFFC);
    }
    /* enter 0, 2 (C8 00 00 02): level 2 reads [SS:BP - 2] then pushes it. */
    {
        static const uint8_t code[] = {0xC8, 0x00, 0x00, 0x02};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0x1000;
        g_mem[0x0FFE] = 0xAA;
        g_mem[0x0FFF] = 0xAA;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0xFFFC);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF8);
        CHECK_I64(g_mem[0xFFFA] | (g_mem[0xFFFB] << 8), 0xAAAA);
        CHECK_I64(g_mem[0xFFF8] | (g_mem[0xFFF9] << 8), 0xFFFC);
        CHECK_I64(g_mem[0xFFFC] | (g_mem[0xFFFD] << 8), 0x1000);
    }
    /* enter 0x10, 0 in 64-bit mode: 8-byte slot. */
    {
        static const uint8_t code[] = {0xC8, 0x10, 0x00, 0x00};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0x1234;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0xFFFFFFFFFFFFFFF0ULL);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFFFFFFFFFFFFE0ULL);
        CHECK_I64(g_mem[0xFFF0], 0x34);
        CHECK_I64(g_mem[0xFFF1], 0x12);
    }
    /* leave (C9) 16-bit: SP = BP, pop BP, SP += 2. */
    {
        static const uint8_t code[] = {0xC9};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0xFFFC;
        g_cpu.gpr[EXEC_SP] = 0xFFEC;
        g_mem[0xFFFC] = 0x34;
        g_mem[0xFFFD] = 0x12;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0x1234);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFFE);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.ip, 0x101);
    }
    /* leave (C9) 64-bit: 8-byte pop. */
    {
        static const uint8_t code[] = {0xC9};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BP] = 0x200;
        g_cpu.gpr[EXEC_SP] = 0x100;
        for (int i = 0; i < 8; i++) {
            g_mem[0x200 + i] = (uint8_t)(0x11 * (i + 1));
        }
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BP], 0x8877665544332211ULL);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x208);
    }

    /* imul ax, bx (0F AF C3): 3 * 5 = 15, CF=OF=0, ZF stays. */
    {
        static const uint8_t code[] = {0x0F, 0xAF, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 3;
        g_cpu.gpr[EXEC_BX] = 5;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_ZF) | fl(EXEC_F_CF) | fl(EXEC_F_OF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 15);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* imul ax, bx with negative operands: -2 * 3 = -6 fits -> CF=OF=0. */
    {
        static const uint8_t code[] = {0x0F, 0xAF, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFE;
        g_cpu.gpr[EXEC_BX] = 3;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFA);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) == 0);
    }
    /* imul ax, bx truncation: 0x4000 * 4 = 0x10000 -> AX=0, CF=OF=1. */
    {
        static const uint8_t code[] = {0x0F, 0xAF, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x4000;
        g_cpu.gpr[EXEC_BX] = 4;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);
    }
    /* imul eax, ebx truncation: 0x10000 * 0x10000 = 2^32 -> EAX=0, CF=OF=1. */
    {
        static const uint8_t code[] = {0x0F, 0xAF, 0xC3};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x00010000;
        g_cpu.gpr[EXEC_BX] = 0x00010000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);
    }
    /* imul rax, rbx (48 0F AF C3): 64-bit truncation uses mul_s64. */
    {
        static const uint8_t code[] = {0x48, 0x0F, 0xAF, 0xC3};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0000000100000000ULL;
        g_cpu.gpr[EXEC_BX] = 0x0000000100000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);

        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFULL; /* -1 */
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFFFFFFFFFFFFFEULL);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) == 0);
    }
    /* imul ax, [bx] (0F AF 07): memory operand at md.width, 2 data bytes. */
    {
        static const uint8_t code[] = {0x0F, 0xAF, 0x07};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 4;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 3;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 12);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* imul ax, bx, 3 (6B C3 03): 4 * 3 = 12. */
    {
        static const uint8_t code[] = {0x6B, 0xC3, 0x03};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 4;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 12);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* imul ax, bx, 0x1234 (69 C3 34 12): 2 * 0x1234 = 0x2468. */
    {
        static const uint8_t code[] = {0x69, 0xC3, 0x34, 0x12};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x2468);
        CHECK_I64(g_cpu.ip, 0x104);
    }
    /* imul ax, bx, -1 (6B C3 FF): 5 * -1 = -5 fits -> CF=OF=0. */
    {
        static const uint8_t code[] = {0x6B, 0xC3, 0xFF};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 5;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFB);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
    }
    /* imul ax, bx, 127 (6B C3 7F) truncation: 512 * 127 = 65024 -> CF=OF=1. */
    {
        static const uint8_t code[] = {0x6B, 0xC3, 0x7F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 512;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFE00);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);
    }
    /* imul eax, ebx, 0x12345678 (69 C3 78 56 34 12): 2 * imm fits. */
    {
        static const uint8_t code[] = {0x69, 0xC3, 0x78, 0x56, 0x34, 0x12};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x2468ACF0ULL);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) == 0);
        CHECK_I64(g_cpu.ip, 0x106);
    }
    /* imul rax, rbx, 0x12345678 (48 69 C3 78 56 34 12): imm32 sign-extended. */
    {
        static const uint8_t code[] = {0x48, 0x69, 0xC3, 0x78, 0x56, 0x34, 0x12};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 1;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678ULL);
        CHECK_I64(g_cpu.ip, 0x107);
    }
    /* imul rax, rbx, 3 (48 6B C3 03) truncation at 64 bits. */
    {
        static const uint8_t code[] = {0x48, 0x6B, 0xC3, 0x03};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x4000000000000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xC000000000000000ULL);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK((g_cpu.flags & fl(EXEC_F_OF)) != 0);
    }
    /* imul ax, word [bx], 5 (6B 07 05): memory operand, cycle 1 + 2 = 3. */
    {
        static const uint8_t code[] = {0x6B, 0x07, 0x05};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 7;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 35);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }

    /* movzx ax, bl (0F B6 C3): 0xF0 zero-extends to 0x00F0; flags unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xB6, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0x12F0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x00F0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* movzx ax, bh (0F B6 C7): high-byte register bank without REX. */
    {
        static const uint8_t code[] = {0x0F, 0xB6, 0xC7};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x12F0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0012);
    }
    /* movsx ax, bl (0F BE C3): 0xF0 sign-extends to 0xFFF0. */
    {
        static const uint8_t code[] = {0x0F, 0xBE, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x12F0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFF0);
    }
    /* movzx ax, bx (0F B7 C3) / movsx ax, bx (0F BF C3). */
    {
        static const uint8_t code[] = {0x0F, 0xB7, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x8000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x8000);
    }
    {
        static const uint8_t code[] = {0x0F, 0xBF, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x8000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x8000);
    }
    /* movsx eax, bl (0F BE C3) 32-bit: 0x80 -> 0xFFFFFF80. */
    {
        static const uint8_t code[] = {0x0F, 0xBE, 0xC3};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x80;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFFFF80ULL);
    }
    /* movzx eax, bx (0F B7 C3) 32-bit: 0x8000 -> 0x00008000. */
    {
        static const uint8_t code[] = {0x0F, 0xB7, 0xC3};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x8000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x00008000ULL);
    }
    /* 66 0F B6 C3 (movzx ax, bl) 32-bit: writes only the low 16 bits. */
    {
        static const uint8_t code[] = {0x66, 0x0F, 0xB6, 0xC3};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12345678ULL;
        g_cpu.gpr[EXEC_BX] = 0x000000F0ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x123400F0ULL);
        CHECK_I64(g_cpu.ip, 0x104);
    }
    /* 64-bit movzx/movsx (48 0F B6/BE/B7/BF C3). */
    {
        static const uint8_t code_b6[] = {0x48, 0x0F, 0xB6, 0xC3};
        setup_bits(64, 0x100, code_b6, sizeof code_b6);
        g_cpu.gpr[EXEC_BX] = 0x80;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x80);
    }
    {
        static const uint8_t code_be[] = {0x48, 0x0F, 0xBE, 0xC3};
        setup_bits(64, 0x100, code_be, sizeof code_be);
        g_cpu.gpr[EXEC_BX] = 0x80;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFFFFFFFFFFFF80ULL);
    }
    {
        static const uint8_t code_bf[] = {0x48, 0x0F, 0xBF, 0xC3};
        setup_bits(64, 0x100, code_bf, sizeof code_bf);
        g_cpu.gpr[EXEC_BX] = 0x8000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFFFFFFFFFF8000ULL);
    }
    /* 64-bit REX.B source r8b (41 0F B6 C0 / 49 0F B6 C0 / 41 0F BE C0). */
    {
        static const uint8_t code[] = {0x41, 0x0F, 0xB6, 0xC0};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[8] = 0x1AB;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xAB);
    }
    {
        static const uint8_t code[] = {0x49, 0x0F, 0xB6, 0xC0};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[8] = 0x1AB;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xAB);
    }
    {
        static const uint8_t code[] = {0x41, 0x0F, 0xBE, 0xC0};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[8] = 0x180;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFFFFFF80ULL);
    }
    /* Memory sources: movzx ax, byte [bx] (0F B6 07) and
     * movsx ax, byte [bx+4] (0F BE 47 04); cycle 1 + 1 = 2. */
    {
        static const uint8_t code[] = {0x0F, 0xB6, 0x07};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x80;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0080);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    {
        static const uint8_t code[] = {0x0F, 0xBE, 0x47, 0x04};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2004] = 0x80;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xFF80);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
}

static void phase6_gate_case(const char *profile_name, int bits, const uint8_t *code, size_t n,
                             ExecResult expect) {
    const CpuDef *p = cpu_lookup(profile_name);
    setup_bits(bits, 0x100, code, n);
    CHECK(p != NULL);
    g_cpu.profile = p;
    g_cpu.gpr[EXEC_SP] = bits == 16 ? 0xFFF8 : (bits == 32 ? 0xFFFFF000ULL : 0xFFFFFFFFFFFFF000ULL);
    g_cpu.gpr[EXEC_BP] = 0x1000;
    g_cpu.gpr[EXEC_AX] = 1;
    g_cpu.gpr[EXEC_BX] = 2;
    g_cpu.gpr[EXEC_CX] = 3;
    g_cpu.gpr[EXEC_DX] = 4;
    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == expect);
    if (expect != EXEC_OK) {
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

static void phase6_profile_gating(void) {
    /* ADR-0288 D4: i80186 required for 60/61/68/6A/69/6B/C8/C9, i386 for
     * 0F AF/B6/B7/BE/BF; 9E/9F/D7 stay baseline. */

    /* 8086 profile: baseline extras still execute. */
    {
        static const uint8_t code_lahf[] = {0x9F};
        setup_bits(16, 0x100, code_lahf, sizeof code_lahf);
        g_cpu.profile = cpu_lookup("8086");
        CHECK(g_cpu.profile != NULL);
        g_cpu.gpr[EXEC_AX] = 0x1200;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0200);
    }
    {
        static const uint8_t code_sahf[] = {0x9E};
        setup_bits(16, 0x100, code_sahf, sizeof code_sahf);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.flags = 0;
        g_cpu.gpr[EXEC_AX] = 0xD700;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0x00D5);
    }
    {
        static const uint8_t code_xlat[] = {0xD7};
        setup_bits(16, 0x100, code_xlat, sizeof code_xlat);
        g_cpu.profile = cpu_lookup("8086");
        g_cpu.gpr[EXEC_AX] = 0x0001;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2001] = 0x42;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x42);
    }

    /* 8086 profile, 16-bit: every 186/386 form raises EXEC_ERR_UD with zero
     * state change (PUSHA/POPA, PUSH imm, IMUL 69/6B/0F AF, ENTER/LEAVE,
     * MOVZX/MOVSX). */
    {
        static const uint8_t c60[] = {0x60};
        static const uint8_t c61[] = {0x61};
        static const uint8_t c6a[] = {0x6A, 0x7F};
        static const uint8_t c68[] = {0x68, 0x34, 0x12};
        static const uint8_t c69[] = {0x69, 0xC3, 0x34, 0x12};
        static const uint8_t c6b[] = {0x6B, 0xC3, 0x03};
        static const uint8_t cc8[] = {0xC8, 0x10, 0x00, 0x00};
        static const uint8_t cc9[] = {0xC9};
        static const uint8_t caf[] = {0x0F, 0xAF, 0xC3};
        static const uint8_t cb6[] = {0x0F, 0xB6, 0xC3};
        static const uint8_t cb7[] = {0x0F, 0xB7, 0xC3};
        static const uint8_t cbe[] = {0x0F, 0xBE, 0xC3};
        static const uint8_t cbf[] = {0x0F, 0xBF, 0xC3};
        phase6_gate_case("8086", 16, c60, sizeof c60, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, c61, sizeof c61, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, c6a, sizeof c6a, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, c68, sizeof c68, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, c69, sizeof c69, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, c6b, sizeof c6b, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, cc8, sizeof cc8, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, cc9, sizeof cc9, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, caf, sizeof caf, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, cb6, sizeof cb6, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, cb7, sizeof cb7, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, cbe, sizeof cbe, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, cbf, sizeof cbf, EXEC_ERR_UD);

        /* 80186 profile: 186 forms execute, 386 forms still raise #UD. */
        phase6_gate_case("80186", 16, c60, sizeof c60, EXEC_OK);
        phase6_gate_case("80186", 16, c61, sizeof c61, EXEC_OK);
        phase6_gate_case("80186", 16, c6a, sizeof c6a, EXEC_OK);
        phase6_gate_case("80186", 16, c68, sizeof c68, EXEC_OK);
        phase6_gate_case("80186", 16, c69, sizeof c69, EXEC_OK);
        phase6_gate_case("80186", 16, c6b, sizeof c6b, EXEC_OK);
        phase6_gate_case("80186", 16, cc8, sizeof cc8, EXEC_OK);
        phase6_gate_case("80186", 16, cc9, sizeof cc9, EXEC_OK);
        phase6_gate_case("80186", 16, caf, sizeof caf, EXEC_ERR_UD);
        phase6_gate_case("80186", 16, cb6, sizeof cb6, EXEC_ERR_UD);
        phase6_gate_case("80186", 16, cb7, sizeof cb7, EXEC_ERR_UD);
        phase6_gate_case("80186", 16, cbe, sizeof cbe, EXEC_ERR_UD);
        phase6_gate_case("80186", 16, cbf, sizeof cbf, EXEC_ERR_UD);

        /* 386dx profile in 16-bit mode: all forms execute. */
        phase6_gate_case("386dx", 16, c60, sizeof c60, EXEC_OK);
        phase6_gate_case("386dx", 16, caf, sizeof caf, EXEC_OK);
        phase6_gate_case("386dx", 16, cb6, sizeof cb6, EXEC_OK);
        phase6_gate_case("386dx", 16, cbe, sizeof cbe, EXEC_OK);

        /* 32-bit 386dx profile: i80186 is in the i386 closure. */
        static const uint8_t c69_32[] = {0x69, 0xC3, 0x78, 0x56, 0x34, 0x12};
        phase6_gate_case("386dx", 32, c69_32, sizeof c69_32, EXEC_OK);
        phase6_gate_case("386dx", 32, caf, sizeof caf, EXEC_OK);

        /* 64-bit core2 profile: 186/386 forms execute; 60/61 stay mode-invalid. */
        static const uint8_t c68_64[] = {0x68, 0x78, 0x56, 0x34, 0x12};
        static const uint8_t caf_64[] = {0x48, 0x0F, 0xAF, 0xC3};
        phase6_gate_case("core2", 64, c68_64, sizeof c68_64, EXEC_OK);
        phase6_gate_case("core2", 64, caf_64, sizeof caf_64, EXEC_OK);
        phase6_gate_case("core2", 64, c60, sizeof c60, EXEC_ERR_UNSUPPORTED);
        phase6_gate_case("core2", 64, c61, sizeof c61, EXEC_ERR_UNSUPPORTED);
    }

    /* Gate precedence: on a too-old profile the gate runs before ModRM and
     * immediate fetches, so missing operand bytes still return EXEC_ERR_UD;
     * on a profile with the key the same bytes return EXEC_ERR_TRUNCATED. */
    {
        static const uint8_t no_rm_af[] = {0x0F, 0xAF};
        static const uint8_t no_rm_b6[] = {0x0F, 0xB6};
        static const uint8_t no_imm68[] = {0x68};
        static const uint8_t no_imm6a[] = {0x6A};
        static const uint8_t no_imm6b[] = {0x6B, 0xC3};
        phase6_gate_case("8086", 16, no_rm_af, sizeof no_rm_af, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, no_rm_b6, sizeof no_rm_b6, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, no_imm68, sizeof no_imm68, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, no_imm6a, sizeof no_imm6a, EXEC_ERR_UD);
        phase6_gate_case("8086", 16, no_imm6b, sizeof no_imm6b, EXEC_ERR_UD);
        phase6_gate_case("386dx", 16, no_rm_af, sizeof no_rm_af, EXEC_ERR_TRUNCATED);
        phase6_gate_case("386dx", 16, no_rm_b6, sizeof no_rm_b6, EXEC_ERR_TRUNCATED);
        phase6_gate_case("80186", 16, no_imm68, sizeof no_imm68, EXEC_ERR_TRUNCATED);
        phase6_gate_case("80186", 16, no_imm6a, sizeof no_imm6a, EXEC_ERR_TRUNCATED);
        phase6_gate_case("80186", 16, no_imm6b, sizeof no_imm6b, EXEC_ERR_TRUNCATED);
    }

    /* Segmented 16-bit + 8086 profile: a gated 186 instruction delivers
     * vector 6 through the IVT (faulting IP = 0x0100), commits the 6-byte
     * frame, leaves counters at zero and does not execute the PUSH imm. */
    {
        static const uint8_t code[] = {0x6A, 0x7F};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("8086");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341; /* IF | TF | ZF | CF */
        g_seg_mem[0x18] = 0x00;
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00;
        g_seg_mem[0x1B] = 0x20;
        for (int i = 0; i < 6; i++) {
            g_seg_mem[0x2FFF2 + i] = 0xFF;
        }
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_cpu.seg[0], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00); /* faulting IP = 0x0100 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41);
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(g_cpu.step_data_bytes, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }

    /* Segmented 16-bit + 80186 profile: the same bytes execute and push. */
    {
        static const uint8_t code[] = {0x6A, 0x7F};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("80186");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF6);
        CHECK_I64(g_seg_mem[0x2FFF6] | (g_seg_mem[0x2FFF7] << 8), 0x007F);
        CHECK_I64(g_cpu.ip, 0x0102);
    }
}

/* TC-482 / ADR-0289 D2: SDM Vol.2 Jcc/SETcc/CMOVcc condition table. */
static int cc_holds(int cc, uint16_t flags) {
    int cf = (flags & fl(EXEC_F_CF)) != 0, zf = (flags & fl(EXEC_F_ZF)) != 0;
    int sf = (flags & fl(EXEC_F_SF)) != 0, of = (flags & fl(EXEC_F_OF)) != 0;
    int pf = (flags & fl(EXEC_F_PF)) != 0;
    switch (cc) {
    case 0x0:
        return of; /* O */
    case 0x1:
        return !of; /* NO */
    case 0x2:
        return cf; /* B/C/NAE */
    case 0x3:
        return !cf; /* AE/NB/NC */
    case 0x4:
        return zf; /* E/Z */
    case 0x5:
        return !zf; /* NE/NZ */
    case 0x6:
        return cf || zf; /* BE/NA */
    case 0x7:
        return !cf && !zf; /* A/NBE */
    case 0x8:
        return sf; /* S */
    case 0x9:
        return !sf; /* NS */
    case 0xA:
        return pf; /* P/PE */
    case 0xB:
        return !pf; /* NP/PO */
    case 0xC:
        return sf != of; /* L/NGE */
    case 0xD:
        return sf == of; /* GE/NL */
    case 0xE:
        return zf || (sf != of); /* LE/NG */
    default:
        return !zf && (sf == of); /* G/NLE */
    }
}

static void phase7_conditions(void) {
    /* SETcc (0F 90..9F /0) and CMOVcc (0F 40..4F /r): SDM Vol.2 pages; NASM
     * 3.02 bytes verified 2026-12-29 (0f 90 c0, 0f 94 07, 0f 95 c4, 0f 44 c3,
     * 0f 45 0c, 0f 94 c0, 0f 95 03, 0f 44 c3, 0f 45 4e 04, 0f 94 c0,
     * 41 0f 95 c0, 48 0f 44 c3, 0f 45 03). */

    /* SETcc all 16 condition codes x flag combinations: AL = cond ? 1 : 0,
     * AH and all flags unchanged, IP advances 3, cycle 1. */
    {
        const uint16_t combos[] = {
            0,
            fl(EXEC_F_CF),
            fl(EXEC_F_ZF),
            fl(EXEC_F_SF),
            fl(EXEC_F_OF),
            fl(EXEC_F_PF),
            (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_ZF)),
            (uint16_t)(fl(EXEC_F_SF) | fl(EXEC_F_OF)),
            (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_SF) |
                       fl(EXEC_F_OF)),
        };
        for (int cc = 0; cc < 16; cc++) {
            for (size_t k = 0; k < sizeof combos / sizeof combos[0]; k++) {
                uint8_t code[3] = {0x0F, (uint8_t)(0x90 + cc), 0xC0};
                setup(0x100, code, sizeof code);
                g_cpu.gpr[EXEC_AX] = 0xAA00;
                g_cpu.flags = combos[k];
                int want = cc_holds(cc, combos[k]) ? 1 : 0;
                CHECK(exec_step(&g_cpu) == EXEC_OK);
                CHECK_I64(g_cpu.gpr[EXEC_AX], 0xAA00u | (uint64_t)want);
                CHECK_I64(g_cpu.flags, combos[k]);
                CHECK_I64(g_cpu.ip, 0x103);
                CHECK_I64(exec_cycle_count(&g_cpu), 1);
            }
        }
    }
    /* SETcc 8-bit register bank: 0F 95 C4 (setnz ah) without REX writes AH;
     * 40 0F 95 C4 (REX present) makes rm=4 SPL; 41 0F 95 C0 sets r8b. */
    {
        static const uint8_t code_ah[] = {0x0F, 0x95, 0xC4};
        setup(0x100, code_ah, sizeof code_ah);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = 0; /* ZF=0 -> NZ true */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0134);
        setup(0x100, code_ah, sizeof code_ah);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0034);

        static const uint8_t code_spl[] = {0x40, 0x0F, 0x95, 0xC4};
        setup_bits(64, 0x100, code_spl, sizeof code_spl);
        g_cpu.gpr[EXEC_SP] = 0x1234;
        g_cpu.flags = 0; /* ZF=0 -> NZ true, writes SPL (low byte of RSP) */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0x1201);
        CHECK_I64(g_cpu.ip, 0x104);

        static const uint8_t code_r8[] = {0x41, 0x0F, 0x95, 0xC0};
        setup_bits(64, 0x100, code_r8, sizeof code_r8);
        g_cpu.gpr[8] = 0xAB00;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[8], 0xAB01);
        setup_bits(64, 0x100, code_r8, sizeof code_r8);
        g_cpu.gpr[8] = 0xAB00;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[8], 0xAB00);
    }
    /* SETcc memory destination: 0F 94 07 (setz byte [bx]) writes 1/0 through
     * the write log; cycle 1 + 1 = 2. */
    {
        static const uint8_t code[] = {0x0F, 0x94, 0x07};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 1);
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0xAA;
        g_cpu.flags = 0; /* ZF=0 -> setz writes 0 */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0);
    }
    /* SETcc memory write out of bounds: EXEC_ERR_MEM_RANGE, zero state change. */
    {
        static const uint8_t code[] = {0x0F, 0x95, 0x03}; /* setnz byte [ebx] */
        static uint8_t flat[0x10000];
        setup_flat_mem(32, 0x100, flat, sizeof flat, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x00010000; /* one past the end */
        g_cpu.gpr[EXEC_AX] = 0x12345678;
        g_cpu.flags = 0;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 66/REX.W do not change SETcc's byte operand: 66 0F 94 C0 in 32-bit and
     * 48 0F 94 C0 in 64-bit still write AL only. */
    {
        static const uint8_t code32[] = {0x66, 0x0F, 0x94, 0xC0};
        setup_bits(32, 0x100, code32, sizeof code32);
        g_cpu.gpr[EXEC_AX] = 0x12345678;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345601);
        CHECK_I64(g_cpu.ip, 0x104);

        static const uint8_t code64[] = {0x48, 0x0F, 0x94, 0xC0};
        setup_bits(64, 0x100, code64, sizeof code64);
        g_cpu.gpr[EXEC_AX] = 0x12345678;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345600);
        CHECK_I64(g_cpu.ip, 0x104);
    }
    /* SETcc non-/0 encodings are rejected with zero state change:
     * 0F 90 C8 (reg=1), 0F 94 0F (memory reg=1), 44 0F 95 C0 (REX.R). */
    {
        static const uint8_t bad1[] = {0x0F, 0x90, 0xC8};
        static const uint8_t bad2[] = {0x0F, 0x94, 0x0F};
        static const uint8_t bad3[] = {0x44, 0x0F, 0x95, 0xC0};
        setup(0x100, bad1, sizeof bad1);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup(0x100, bad2, sizeof bad2);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x55;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK_I64(g_mem[0x2000], 0x55);

        setup_bits(64, 0x100, bad3, sizeof bad3);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* SETcc / CMOVcc truncated operands return EXEC_ERR_TRUNCATED. */
    {
        static const uint8_t no_rm_set[] = {0x0F, 0x90};
        static const uint8_t no_rm_cmov[] = {0x0F, 0x44};
        setup(0x100, no_rm_set, sizeof no_rm_set);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        setup(0x100, no_rm_cmov, sizeof no_rm_cmov);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    }

    /* CMOVcc 16-bit (0F 44 C3 = cmovz ax, bx): taken when ZF=1, flags kept. */
    {
        static const uint8_t code[] = {0x0F, 0x44, 0xC3};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1111;
        g_cpu.gpr[EXEC_BX] = 0x2222;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x2222);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1111;
        g_cpu.gpr[EXEC_BX] = 0x2222;
        g_cpu.flags = fl(EXEC_F_CF); /* ZF=0: not taken */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1111);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
    }
    /* CMOVcc 32-bit register and memory source (0F 45 4E 04 = cmovnz ecx,
     * [esi+4]); the source is read even when the condition is false. */
    {
        static const uint8_t code_reg[] = {0x0F, 0x44, 0xC3};
        setup_bits(32, 0x100, code_reg, sizeof code_reg);
        g_cpu.gpr[EXEC_AX] = 0x11111111;
        g_cpu.gpr[EXEC_BX] = 0x22222222;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x22222222);

        static const uint8_t code_mem[] = {0x0F, 0x45, 0x4E, 0x04};
        setup_bits(32, 0x100, code_mem, sizeof code_mem);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 0xAAAAAAAA;
        g_mem[0x2004] = 0x78;
        g_mem[0x2005] = 0x56;
        g_mem[0x2006] = 0x34;
        g_mem[0x2007] = 0x12;
        g_cpu.flags = 0; /* ZF=0 -> taken */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0x12345678);
        CHECK_I64(g_cpu.ip, 0x104);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);

        setup_bits(32, 0x100, code_mem, sizeof code_mem);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 0xAAAAAAAA;
        g_mem[0x2004] = 0x78;
        g_mem[0x2005] = 0x56;
        g_mem[0x2006] = 0x34;
        g_mem[0x2007] = 0x12;
        g_cpu.flags = fl(EXEC_F_ZF); /* false: source still read (4 data bytes) */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0xAAAAAAAA);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* CMOVcc 64-bit: 48 0F 44 C3 (cmovz rax, rbx); 0F 45 03 (cmovnz eax,
     * dword [rbx]) keeps the upper 32 bits of RAX (engine convention). */
    {
        static const uint8_t code[] = {0x48, 0x0F, 0x44, 0xC3};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1111111111111111ULL;
        g_cpu.gpr[EXEC_BX] = 0x2222222222222222ULL;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x2222222222222222ULL);
        CHECK_I64(g_cpu.ip, 0x104);

        static const uint8_t code32dst[] = {0x0F, 0x45, 0x03};
        setup_bits(64, 0x100, code32dst, sizeof code32dst);
        g_cpu.gpr[EXEC_AX] = 0x1111111122222222ULL;
        g_cpu.gpr[EXEC_BX] = 0x3000;
        g_mem[0x3000] = 0x88;
        g_mem[0x3001] = 0x77;
        g_mem[0x3002] = 0x66;
        g_mem[0x3003] = 0x55;
        g_cpu.flags = 0; /* ZF=0 -> taken */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000055667788ULL);
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* CMOVcc with a false condition still reads memory: an out-of-range
     * source returns EXEC_ERR_MEM_RANGE with full rollback (ADR-0289 A10). */
    {
        static const uint8_t code[] = {0x0F, 0x45, 0x0E}; /* cmovnz ecx, [esi] */
        static uint8_t flat[0x10000];
        setup_flat_mem(32, 0x100, flat, sizeof flat, code, sizeof code);
        g_cpu.gpr[EXEC_SI] = 0x00010000; /* out of range */
        g_cpu.gpr[EXEC_CX] = 0x12345678;
        g_cpu.flags = fl(EXEC_F_ZF); /* false */
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

static void phase7_bitops(void) {
    /* BT/BTS/BTR/BTC (0F A3/AB/B3/BB /r, 0F BA /4..7 ib), BSF/BSR (0F BC/BD)
     * and SHLD/SHRD (0F A4/A5/AC/AD): SDM Vol.2 pages + SDM Vol.1 §3.1.2.5;
     * NASM 3.02 bytes verified 2026-12-29 (0f a3 c8, 0f ab 07, 0f b3 f2,
     * 0f ba f9 05, 0f ba e0 03, 0f bc c3, 0f bd 14, 0f a4 d8 03, 0f ad d8,
     * 0f ab 03, 48 0f a3 c8, 48 0f ab 03, 48 0f b3 f2, 48 0f ba f9 05,
     * 48 0f bc c3, 0f bd 16, 48 0f a4 d8 03, 48 0f ad d8). */

    /* BT ax, cx (0F A3 C8): CF <- bit (CX & 15) of AX; other flags unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xA3, 0xC8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0004;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_ZF) | fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_SF) | fl(EXEC_F_CF));
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0004;
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0);

        /* Register destination masks the bit index: 18 & 15 = 2. */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0004;
        g_cpu.gpr[EXEC_CX] = 18;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
    }
    /* BTS/BTR/BTC register forms: CF = original bit, then set/clear/invert. */
    {
        static const uint8_t code_bts[] = {0x0F, 0xAB, 0xC8}; /* bts ax, cx */
        static const uint8_t code_btr[] = {0x0F, 0xB3, 0xF2}; /* btr dx, si */
        static const uint8_t code_btc[] = {0x0F, 0xBB, 0xC8}; /* btc ax, cx */
        setup(0x100, code_bts, sizeof code_bts);
        g_cpu.gpr[EXEC_AX] = 0x0000;
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0008);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF)); /* CF = original bit 3 = 0 */

        setup(0x100, code_bts, sizeof code_bts);
        g_cpu.gpr[EXEC_AX] = 0x0008;
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0008);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        setup(0x100, code_btr, sizeof code_btr);
        g_cpu.gpr[EXEC_DX] = 0x0008;
        g_cpu.gpr[EXEC_SI] = 3;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        setup(0x100, code_btr, sizeof code_btr);
        g_cpu.gpr[EXEC_DX] = 0x0000;
        g_cpu.gpr[EXEC_SI] = 3;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
        CHECK_I64(g_cpu.flags, 0);

        setup(0x100, code_btc, sizeof code_btc);
        g_cpu.gpr[EXEC_AX] = 0x0004;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        setup(0x100, code_btc, sizeof code_btc);
        g_cpu.gpr[EXEC_AX] = 0x0000;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0004);
        CHECK_I64(g_cpu.flags, 0);
    }
    /* BT* immediate forms (0F BA /4../7 ib): no address displacement; the
     * immediate is masked modulo the operand size (0x13 & 15 = 3). */
    {
        static const uint8_t code_bt[] = {0x0F, 0xBA, 0xE0, 0x03};   /* bt ax, 3 */
        static const uint8_t code_bts[] = {0x0F, 0xBA, 0xE8, 0x04};  /* bts ax, 4 */
        static const uint8_t code_btr[] = {0x0F, 0xBA, 0xF0, 0x04};  /* btr ax, 4 */
        static const uint8_t code_btc[] = {0x0F, 0xBA, 0xF9, 0x05};  /* btc cx, 5 */
        static const uint8_t code_mask[] = {0x0F, 0xBA, 0xE0, 0x13}; /* bt ax, 0x13 */
        setup(0x100, code_bt, sizeof code_bt);
        g_cpu.gpr[EXEC_AX] = 0x0008;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(g_cpu.ip, 0x104);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);

        setup(0x100, code_bt, sizeof code_bt);
        g_cpu.gpr[EXEC_AX] = 0xF7F7; /* bit 3 = 0 */
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, 0);

        setup(0x100, code_bts, sizeof code_bts);
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0010);
        CHECK_I64(g_cpu.flags, 0);

        setup(0x100, code_btr, sizeof code_btr);
        g_cpu.gpr[EXEC_AX] = 0x0010;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        setup(0x100, code_btc, sizeof code_btc);
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0x0020);
        CHECK_I64(g_cpu.flags, 0);

        setup(0x100, code_btc, sizeof code_btc);
        g_cpu.gpr[EXEC_CX] = 0x0020;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        setup(0x100, code_mask, sizeof code_mask);
        g_cpu.gpr[EXEC_AX] = 0x0008; /* bit 3 set; 0x13 & 15 = 3 */
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
    }
    /* 0F BA invalid /reg (outside 4..7) or REX.R: EXEC_ERR_UNSUPPORTED with
     * zero state change; missing imm8 returns EXEC_ERR_TRUNCATED. */
    {
        static const uint8_t bad0[] = {0x0F, 0xBA, 0xC0, 0x03};          /* /0 */
        static const uint8_t bad3[] = {0x0F, 0xBA, 0xD8, 0x03};          /* /3 */
        static const uint8_t bad_rex[] = {0x44, 0x0F, 0xBA, 0xE0, 0x03}; /* REX.R */
        static const uint8_t no_imm[] = {0x0F, 0xBA, 0xE0};
        setup(0x100, bad0, sizeof bad0);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = fl(EXEC_F_CF);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup(0x100, bad3, sizeof bad3);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup_bits(64, 0x100, bad_rex, sizeof bad_rex);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup(0x100, no_imm, sizeof no_imm);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* Memory BT*: 0F AB 07 (bts word [bx], ax) reads then writes the word;
     * register bit offsets use SDM bit-string word displacement
     * (16-bit: delta = arithmetic shift right by 4). */
    {
        static const uint8_t code_bts[] = {0x0F, 0xAB, 0x07};
        static const uint8_t code_bt[] = {0x0F, 0xA3, 0x07};
        static const uint8_t code_btc[] = {0x0F, 0xBB, 0x07};
        setup(0x100, code_bts, sizeof code_bts);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 0x0003;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x08);
        CHECK_I64(g_mem[0x2001], 0x00);
        CHECK_I64(g_cpu.flags, 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);

        /* Offset 17 -> word delta 1 (address 0x2002), bit 1. */
        setup(0x100, code_bt, sizeof code_bt);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 17;
        g_mem[0x2002] = 0x02;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);

        /* Negative offset 0xFFFE (-2): delta -1 -> address 0x1FFE, bit 14. */
        setup(0x100, code_bt, sizeof code_bt);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 0xFFFE;
        g_mem[0x1FFE] = 0x00;
        g_mem[0x1FFF] = 0x40;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);

        setup(0x100, code_btc, sizeof code_btc);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 0x0001;
        g_mem[0x2000] = 0x00;
        g_mem[0x2001] = 0x00;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x02);
        CHECK_I64(g_mem[0x2001], 0x00);
        CHECK_I64(g_cpu.flags, 0);
    }
    /* 32-bit and 64-bit memory BT*: 0F A3 0B (bt dword [ebx], ecx) with
     * ECX = -1 selects word delta -1, bit 31; 48 0F AB 03 (bts qword [rbx],
     * rax) with RAX = 66 selects word delta 1 (address 0x2008), bit 2. */
    {
        static const uint8_t code32[] = {0x0F, 0xA3, 0x0B};
        setup_bits(32, 0x100, code32, sizeof code32);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 0xFFFFFFFFu; /* -1: delta -1 -> 0x1FFC, bit 31 */
        g_mem[0x1FFC] = 0x00;
        g_mem[0x1FFD] = 0x00;
        g_mem[0x1FFE] = 0x00;
        g_mem[0x1FFF] = 0x80;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);

        setup_bits(32, 0x100, code32, sizeof code32);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 33; /* delta 1 -> 0x2004, bit 1 */
        g_mem[0x2004] = 0x02;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));

        static const uint8_t code64[] = {0x48, 0x0F, 0xAB, 0x03};
        setup_bits(64, 0x100, code64, sizeof code64);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 66; /* delta 1 -> 0x2008, bit 2 */
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2008], 0x04);
        CHECK_I64(g_cpu.flags, 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    /* Memory BT* out of range: EXEC_ERR_MEM_RANGE, zero state change. */
    {
        static const uint8_t code_bt[] = {0x0F, 0xA3, 0x0B};
        static const uint8_t code_bts[] = {0x0F, 0xAB, 0x0B};
        static uint8_t flat[0x10000];
        setup_flat_mem(32, 0x100, flat, sizeof flat, code_bt, sizeof code_bt);
        g_cpu.gpr[EXEC_BX] = 0x00010000;
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.flags = 0;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup_flat_mem(32, 0x100, flat, sizeof flat, code_bts, sizeof code_bts);
        g_cpu.gpr[EXEC_BX] = 0x00010000;
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.flags = 0;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* BSF/BSR: zero source sets ZF and leaves the destination unchanged;
     * non-zero sets ZF=0 and the bit index; other flags unchanged. */
    {
        static const uint8_t code_bsf[] = {0x0F, 0xBC, 0xC3}; /* bsf ax, bx */
        static const uint8_t code_bsr[] = {0x0F, 0xBD, 0x14}; /* bsr dx, [si] */
        setup(0x100, code_bsf, sizeof code_bsf);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_AF) |
                                 fl(EXEC_F_PF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_AF) |
                                   fl(EXEC_F_PF) | fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);

        setup(0x100, code_bsf, sizeof code_bsf);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0x0018; /* bits 3 and 4 */
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 3);
        CHECK_I64(g_cpu.flags, 0);

        setup(0x100, code_bsr, sizeof code_bsr);
        g_cpu.gpr[EXEC_DX] = 0x1234;
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_mem[0x2000] = 0x00;
        g_mem[0x2001] = 0x01; /* 0x0100 -> most significant bit 8 */
        g_cpu.flags = fl(EXEC_F_ZF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 8);
        CHECK_I64(g_cpu.flags, 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);

        setup(0x100, code_bsr, sizeof code_bsr);
        g_cpu.gpr[EXEC_DX] = 0x1234;
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_mem[0x2000] = 0;
        g_mem[0x2001] = 0;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));
    }
    /* 32-bit / 64-bit BSF/BSR. */
    {
        static const uint8_t code_bsf32[] = {0x0F, 0xBC, 0xC3};
        setup_bits(32, 0x100, code_bsf32, sizeof code_bsf32);
        g_cpu.gpr[EXEC_BX] = 0x80000000u;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 31);
        CHECK_I64(g_cpu.flags, 0);

        setup_bits(32, 0x100, code_bsf32, sizeof code_bsf32);
        g_cpu.gpr[EXEC_AX] = 0x55;
        g_cpu.gpr[EXEC_BX] = 0;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x55);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF));

        static const uint8_t code_bsf64[] = {0x48, 0x0F, 0xBC, 0xC3};
        setup_bits(64, 0x100, code_bsf64, sizeof code_bsf64);
        g_cpu.gpr[EXEC_BX] = 0x8000000000000000ULL;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 63);

        static const uint8_t code_bsr64[] = {0x0F, 0xBD, 0x16}; /* bsr edx, [rsi] */
        setup_bits(64, 0x100, code_bsr64, sizeof code_bsr64);
        g_cpu.gpr[EXEC_SI] = 0x2000;
        g_mem[0x2000] = 0x00;
        g_mem[0x2001] = 0x00;
        g_mem[0x2002] = 0x01;
        g_mem[0x2003] = 0x00; /* 0x00010000 -> bit 16 */
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 16);
        CHECK_I64(g_cpu.flags, 0);
    }
    /* SHLD/SHRD 16-bit: 0F A4 D8 03 (shld ax, bx, 3): 2*16-bit concatenation
     * shift. AX=0x1234, BX=0xABCD -> ((0x1234 << 3) | (0xABCD >> 13)) =
     * 0x91A5; CF = bit 13 of 0x1234 = 0; SF=1, ZF=0, PF=1 (0xA5, 4 ones);
     * AF and OF (count != 1) unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xA4, 0xD8, 0x03};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x91A5);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
        CHECK_I64(g_cpu.ip, 0x104);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* SHLD count 1: OF = MSB(result) ^ CF; 0x8000 << 1 with BX=1 -> 0x0000,
     * CF=1, OF=1, ZF=1, PF=1; AF unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xA4, 0xD8, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8000;
        g_cpu.gpr[EXEC_BX] = 0x0001;
        g_cpu.flags = fl(EXEC_F_AF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.flags,
                  fl(EXEC_F_CF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF) | fl(EXEC_F_OF) | fl(EXEC_F_AF));
    }
    /* Count 0 leaves the value and flags unchanged; counts above 16 use the
     * 2*width continuation (17: AX = (BX << 1) & 0xFFFF, CF=0); 32 masks to
     * 0 (5-bit count mask). */
    {
        static const uint8_t code0[] = {0x0F, 0xA4, 0xD8, 0x00};
        static const uint8_t code17[] = {0x0F, 0xA4, 0xD8, 0x11};
        static const uint8_t code32[] = {0x0F, 0xA4, 0xD8, 0x20};
        setup(0x100, code0, sizeof code0);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_ZF) | fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_ZF) | fl(EXEC_F_SF));
        CHECK_I64(g_cpu.ip, 0x104);

        setup(0x100, code17, sizeof code17);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x579A);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));

        setup(0x100, code32, sizeof code32);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.flags = fl(EXEC_F_CF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
    }
    /* SHLD CL form (0F A5 D8): CL=3 -> same result as imm8 3. */
    {
        static const uint8_t code[] = {0x0F, 0xA5, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.gpr[EXEC_CX] = 0x0003;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x91A5);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0x0003);
    }
    /* SHRD 16-bit CL form (0F AD D8): CL=3, AX=0x1234, BX=0xABCD ->
     * (0x1234 >> 3) | (0xABCD << 13) = 0x0246 | 0xA000 = 0xA246;
     * CF = bit 2 of 0x1234 = 1; SF=1, ZF=0, PF=0 (0x46, 3 ones); OF/AF kept. */
    {
        static const uint8_t code[] = {0x0F, 0xAD, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.gpr[EXEC_CX] = 0x0003;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xA246);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF) | fl(EXEC_F_OF) | fl(EXEC_F_AF));
    }
    /* SHRD count 1: OF = MSB(original dest) ^ MSB(result); AX=0x8001,
     * BX=0 -> 0x4000, CF = bit 0 = 1, OF = 1 ^ 0 = 1, PF=1 (0x00). */
    {
        static const uint8_t code[] = {0x0F, 0xAC, 0xD8, 0x01};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x8001;
        g_cpu.gpr[EXEC_BX] = 0x0000;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x4000);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_PF));
    }
    /* SHRD count 17 (0F AC D8 11): AX = (BX >> 1) & 0xFFFF = 0x55E6, CF=0. */
    {
        static const uint8_t code[] = {0x0F, 0xAC, 0xD8, 0x11};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0xABCD;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x55E6);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF));
    }
    /* SHLD memory destination (0F A4 0F 03): word [bx] read and written;
     * count 0 (0F A4 0F 00) reads 2 data bytes but does not write. */
    {
        static const uint8_t code[] = {0x0F, 0xA4, 0x0F, 0x03};
        static const uint8_t code0[] = {0x0F, 0xA4, 0x0F, 0x00};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 0xABCD;
        g_mem[0x2000] = 0x34;
        g_mem[0x2001] = 0x12;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0xA5);
        CHECK_I64(g_mem[0x2001], 0x91);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);

        setup(0x100, code0, sizeof code0);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 0xABCD;
        g_mem[0x2000] = 0x34;
        g_mem[0x2001] = 0x12;
        g_cpu.flags = fl(EXEC_F_CF);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(wl.n, 0);
        CHECK_I64(g_mem[0x2000], 0x34);
        CHECK_I64(g_mem[0x2001], 0x12);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* SHLD memory bounds: flat 32-bit, 0F A4 18 03 (shld dword [eax], ebx, 3)
     * with EAX out of range -> EXEC_ERR_MEM_RANGE, zero state change. */
    {
        static const uint8_t code[] = {0x0F, 0xA4, 0x18, 0x03};
        static uint8_t flat[0x10000];
        setup_flat_mem(32, 0x100, flat, sizeof flat, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x00010000;
        g_cpu.gpr[EXEC_BX] = 0x12345678;
        g_cpu.flags = fl(EXEC_F_CF);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* 32-bit SHLD/SHRD: 0F A4 D8 03 -> 0x91A2B3C4; CF = bit 29 of 0x12345678
     * = 0; SF=1, PF=0 (0xC4, 3 ones); OF/AF kept. 0F AD D8 (CL=3) ->
     * (0x12345678 >> 3) | (0x9ABCDEF0 << 29) = 0x02468ACF; CF = bit 2 = 0;
     * PF=1 (0xCF, 6 ones). */
    {
        static const uint8_t code_shld[] = {0x0F, 0xA4, 0xD8, 0x03};
        setup_bits(32, 0x100, code_shld, sizeof code_shld);
        g_cpu.gpr[EXEC_AX] = 0x12345678;
        g_cpu.gpr[EXEC_BX] = 0x9ABCDEF0u;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_OF) | fl(EXEC_F_AF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x91A2B3C4u);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_SF));

        static const uint8_t code_shrd[] = {0x0F, 0xAD, 0xD8};
        setup_bits(32, 0x100, code_shrd, sizeof code_shrd);
        g_cpu.gpr[EXEC_AX] = 0x12345678;
        g_cpu.gpr[EXEC_BX] = 0x9ABCDEF0u;
        g_cpu.gpr[EXEC_CX] = 0x00000003;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x02468ACFu);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_PF));
    }
    /* 64-bit SHLD/SHRD: 48 0F A4 D8 03 -> ((0x0123456789ABCDEF << 3) |
     * (0xFEDCBA9876543210 >> 61)) = 0x091A2B3C4D5E6F7F; CF = bit 61 = 0;
     * SF=0, PF=0 (0x7F, 7 ones). 48 0F AD D8 (CL=4) -> (RAX >> 4) |
     * (RBX << 60) = 0x0FEDCBA987654321 | 0xF000000000000000 =
     * 0xFFEDCBA987654321; CF = bit 3 of 0x...10 = 0; SF=1, PF=1 (0x21). */
    {
        static const uint8_t code_shld[] = {0x48, 0x0F, 0xA4, 0xD8, 0x03};
        setup_bits(64, 0x100, code_shld, sizeof code_shld);
        g_cpu.gpr[EXEC_AX] = 0x0123456789ABCDEFULL;
        g_cpu.gpr[EXEC_BX] = 0xFEDCBA9876543210ULL;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x091A2B3C4D5E6F7FULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF));
        CHECK_I64(g_cpu.ip, 0x105);

        static const uint8_t code_shrd[] = {0x48, 0x0F, 0xAD, 0xD8};
        setup_bits(64, 0x100, code_shrd, sizeof code_shrd);
        g_cpu.gpr[EXEC_AX] = 0xFEDCBA9876543210ULL;
        g_cpu.gpr[EXEC_BX] = 0x0123456789ABCDEFULL;
        g_cpu.gpr[EXEC_CX] = 4;
        g_cpu.flags = fl(EXEC_F_OF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xFFEDCBA987654321ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
    }
}

static void phase7_exchange(void) {
    /* XADD (0F C0/C1), CMPXCHG (0F B0/B1) and BSWAP (0F C8..CF): SDM Vol.2
     * pages; NASM 3.02 bytes verified 2026-12-29 (0f c0 d8, 0f c1 d8,
     * 0f c1 0f, 0f c1 0b, 0f b0 d8, 0f b1 d8, 0f b1 17, 0f b1 13, 0f c8,
     * 66 0f c8, 48 0f c8, 41 0f c8, 48 0f c1 d8, 48 0f c1 0b, 44 0f b0 c0,
     * 48 0f b1 d8, 48 0f b1 13). */

    /* XADD 8-bit (0F C0 D8): AL=0x7F + BL=0x01 -> AL=0x80, BL=0x7F;
     * flags as ADD 0x7F+0x01: OF=1 (signed overflow), SF=1, AF=1; CF/ZF/PF=0. */
    {
        static const uint8_t code[] = {0x0F, 0xC0, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x007F;
        g_cpu.gpr[EXEC_BX] = 0x0001;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0080);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x007F);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_OF) | fl(EXEC_F_SF) | fl(EXEC_F_AF));
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);

        /* 0xFF + 0x01 -> 0x00, BL=0xFF; CF=1, AF=1, ZF=1, PF=1, OF=0. */
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x00FF;
        g_cpu.gpr[EXEC_BX] = 0x0001;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0000);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x00FF);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF));
    }
    /* XADD 16-bit (0F C1 D8): AX=1 + BX=2 -> AX=3, BX=1; flags as ADD 1+2:
     * PF=1 (3 = 0b11, even parity), CF/OF/SF/ZF/AF=0. */
    {
        static const uint8_t code[] = {0x0F, 0xC1, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_BX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 3);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 1);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_PF));
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* XADD memory forms: 0F C1 0F (xadd [bx], cx), 0F C1 0B (xadd [ebx],
     * ecx), 48 0F C1 0B (xadd qword [rbx], rcx). */
    {
        static const uint8_t code16[] = {0x0F, 0xC1, 0x0F};
        setup(0x100, code16, sizeof code16);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 3;
        g_mem[0x2000] = 5;
        g_mem[0x2001] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 8);
        CHECK_I64(g_mem[0x2001], 0);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 5);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);

        static const uint8_t code32[] = {0x0F, 0xC1, 0x0B};
        setup_bits(32, 0x100, code32, sizeof code32);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 1;
        g_mem[0x2000] = 0xFF;
        g_mem[0x2001] = 0xFF;
        g_mem[0x2002] = 0xFF;
        g_mem[0x2003] = 0xFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000] | (g_mem[0x2001] << 8) | (g_mem[0x2002] << 16) |
                      ((uint64_t)g_mem[0x2003] << 24),
                  0);
        CHECK_I64(g_cpu.gpr[EXEC_CX], 0xFFFFFFFFu);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 9);

        static const uint8_t code64reg[] = {0x48, 0x0F, 0xC1, 0xD8};
        setup_bits(64, 0x100, code64reg, sizeof code64reg);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFULL;
        g_cpu.gpr[EXEC_BX] = 1;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0);
        CHECK(g_cpu.gpr[EXEC_BX] == 0xFFFFFFFFFFFFFFFFULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_PF));

        static const uint8_t code64mem[] = {0x48, 0x0F, 0xC1, 0x0B};
        setup_bits(64, 0x100, code64mem, sizeof code64mem);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_CX] = 0x20;
        g_mem[0x2000] = 0x10;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x30);
        CHECK(g_cpu.gpr[EXEC_CX] == 0x10);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    /* CMPXCHG 8-bit: 0F B0 D8 (cmpxchg al, bl) always compares AL with
     * itself: AL=5, BL=7 -> AL=7, BL=7, ZF=1, PF=1. */
    {
        static const uint8_t code[] = {0x0F, 0xB0, 0xD8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0005;
        g_cpu.gpr[EXEC_BX] = 0x0007;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0007);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x0007);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* CMPXCHG 8-bit memory (0F B0 0F = cmpxchg byte [bx], cl): equal writes
     * the source; mismatch loads the accumulator, leaves memory untouched
     * and emits no write callback. */
    {
        static const uint8_t code[] = {0x0F, 0xB0, 0x0F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0005;
        g_cpu.gpr[EXEC_CX] = 0x0009;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x05;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x09);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0005);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 3);

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0005;
        g_cpu.gpr[EXEC_CX] = 0x0009;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x04;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(wl.n, 0);
        CHECK_I64(g_mem[0x2000], 0x04);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0004); /* accumulator <- destination */
        CHECK_I64(g_cpu.flags, 0);             /* 5 - 4 = 1: no flag set */
        CHECK_I64(exec_cycle_count(&g_cpu), 2);
    }
    /* CMPXCHG 16-bit: 0F B1 CB (cmpxchg bx, cx) equal/mismatch;
     * 0F B1 D8 (cmpxchg ax, bx) compares AL-like AX with itself. */
    {
        static const uint8_t code[] = {0x0F, 0xB1, 0xCB};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0x1234;
        g_cpu.gpr[EXEC_CX] = 0x9999;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x9999);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));

        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0x1235;
        g_cpu.gpr[EXEC_CX] = 0x9999;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x1235); /* destination unchanged */
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1235); /* AX <- destination */
        /* 0x1234 - 0x1235 = 0xFFFF: CF=1, SF=1, PF=1 (0xFF), AF=1, OF=0. */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF) | fl(EXEC_F_PF) | fl(EXEC_F_AF));

        static const uint8_t code_degenerate[] = {0x0F, 0xB1, 0xD8};
        setup(0x100, code_degenerate, sizeof code_degenerate);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.gpr[EXEC_BX] = 0x5678;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x5678);
        CHECK_I64(g_cpu.gpr[EXEC_BX], 0x5678);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
    }
    /* CMPXCHG 32-bit memory (0F B1 13 = cmpxchg [ebx], edx). */
    {
        static const uint8_t code[] = {0x0F, 0xB1, 0x13};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11111111;
        g_cpu.gpr[EXEC_DX] = 0x22222222;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x11;
        g_mem[0x2001] = 0x11;
        g_mem[0x2002] = 0x11;
        g_mem[0x2003] = 0x11;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x22);
        CHECK_I64(g_mem[0x2003], 0x22);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11111111);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));
        CHECK_I64(exec_cycle_count(&g_cpu), 9);

        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11111111;
        g_cpu.gpr[EXEC_DX] = 0x22222222;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x33;
        g_mem[0x2001] = 0x33;
        g_mem[0x2002] = 0x33;
        g_mem[0x2003] = 0x33;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x33); /* mismatch: memory unchanged */
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x33333333);
        /* 0x11111111 - 0x33333333 = 0xDDDDDDDE: CF=1, SF=1, PF=1 (0xDE, 6
         * ones), AF=1 (low nibble 1-3 borrows), OF=0. */
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF) | fl(EXEC_F_PF) | fl(EXEC_F_AF));
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
    }
    /* CMPXCHG 64-bit: 48 0F B1 D8 (cmpxchg rax, rbx) and 48 0F B1 13
     * (cmpxchg [rbx], rdx) equal/mismatch; 44 0F B0 C0 (cmpxchg al, r8b)
     * uses the REX 8-bit bank. */
    {
        static const uint8_t code_reg[] = {0x48, 0x0F, 0xB1, 0xD8};
        setup_bits(64, 0x100, code_reg, sizeof code_reg);
        g_cpu.gpr[EXEC_AX] = 0x1111111111111111ULL;
        g_cpu.gpr[EXEC_BX] = 0x2222222222222222ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x2222222222222222ULL);
        CHECK(g_cpu.gpr[EXEC_BX] == 0x2222222222222222ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));

        static const uint8_t code_mem[] = {0x48, 0x0F, 0xB1, 0x13};
        setup_bits(64, 0x100, code_mem, sizeof code_mem);
        g_cpu.gpr[EXEC_AX] = 0x1111111122222222ULL;
        g_cpu.gpr[EXEC_DX] = 0x3333333344444444ULL;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_mem[0x2000] = 0x22;
        g_mem[0x2001] = 0x22;
        g_mem[0x2002] = 0x22;
        g_mem[0x2003] = 0x22;
        g_mem[0x2004] = 0x11;
        g_mem[0x2005] = 0x11;
        g_mem[0x2006] = 0x11;
        g_mem[0x2007] = 0x11;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x44);
        CHECK_I64(g_mem[0x2007], 0x33);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_ZF) | fl(EXEC_F_PF));

        setup_bits(64, 0x100, code_mem, sizeof code_mem);
        g_cpu.gpr[EXEC_AX] = 0x1111111122222222ULL;
        g_cpu.gpr[EXEC_DX] = 0x3333333344444444ULL;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        for (int i = 0; i < 4; i++) {
            g_mem[0x2000 + i] = 0x66;
            g_mem[0x2004 + i] = 0x55;
        }
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 0x66);
        CHECK_I64(g_mem[0x2007], 0x55);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x5555555566666666ULL);

        static const uint8_t code_r8[] = {0x44, 0x0F, 0xB0, 0xC0};
        setup_bits(64, 0x100, code_r8, sizeof code_r8);
        g_cpu.gpr[EXEC_AX] = 0x0005;
        g_cpu.gpr[8] = 0xAB07;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0007);
        CHECK_I64(g_cpu.gpr[8], 0xAB07);
    }
    /* XADD/CMPXCHG truncated ModRM. */
    {
        static const uint8_t no_rm_xadd[] = {0x0F, 0xC0};
        static const uint8_t no_rm_cmp[] = {0x0F, 0xB0};
        setup(0x100, no_rm_xadd, sizeof no_rm_xadd);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        setup(0x100, no_rm_cmp, sizeof no_rm_cmp);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    }
    /* BSWAP 32-bit (0F C8): 0x11223344 -> 0x44332211; flags unchanged. */
    {
        static const uint8_t code[] = {0x0F, 0xC8};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_ZF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x44332211u);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* BSWAP 16-bit operand size rejected before execution: 0F C8 in 16-bit
     * and 66 0F C8 in 32-bit both return EXEC_ERR_UNSUPPORTED with zero
     * state change (ADR-0289 D4 rule 3). */
    {
        static const uint8_t code16[] = {0x0F, 0xC8};
        static const uint8_t code66[] = {0x66, 0x0F, 0xC8};
        setup(0x100, code16, sizeof code16);
        g_cpu.gpr[EXEC_AX] = 0x1234;
        g_cpu.flags = fl(EXEC_F_CF);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup_bits(32, 0x100, code66, sizeof code66);
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.flags = fl(EXEC_F_CF);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* BSWAP 64-bit: 48 0F C8 (rax), 41 0F C8 (r8d, upper 32 kept),
     * 0F C8 (eax, upper 32 kept). */
    {
        static const uint8_t code64[] = {0x48, 0x0F, 0xC8};
        setup_bits(64, 0x100, code64, sizeof code64);
        g_cpu.gpr[EXEC_AX] = 0x0102030405060708ULL;
        g_cpu.flags = fl(EXEC_F_SF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x0807060504030201ULL);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_SF));
        CHECK_I64(g_cpu.ip, 0x103);

        static const uint8_t code_r8d[] = {0x41, 0x0F, 0xC8};
        setup_bits(64, 0x100, code_r8d, sizeof code_r8d);
        g_cpu.gpr[8] = 0xAABBCCDD11223344ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[8] == 0x0000000044332211ULL);

        static const uint8_t code_eax[] = {0x0F, 0xC8};
        setup_bits(64, 0x100, code_eax, sizeof code_eax);
        g_cpu.gpr[EXEC_AX] = 0x1111111122334455ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000055443322ULL);
    }
}

static void phase7_gate_case(const char *profile_name, int bits, const uint8_t *code, size_t n,
                             ExecResult expect) {
    const CpuDef *p = cpu_lookup(profile_name);
    setup_bits(bits, 0x100, code, n);
    CHECK(p != NULL);
    g_cpu.profile = p;
    g_cpu.gpr[EXEC_SP] = bits == 16 ? 0xFFF8 : (bits == 32 ? 0xFFFFF000ULL : 0xFFFFFFFFFFFFF000ULL);
    g_cpu.gpr[EXEC_BP] = 0x1000;
    g_cpu.gpr[EXEC_AX] = 1;
    g_cpu.gpr[EXEC_BX] = 2;
    g_cpu.gpr[EXEC_CX] = 3;
    g_cpu.gpr[EXEC_DX] = 4;
    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == expect);
    if (expect != EXEC_OK) {
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

static void phase7_profile_gating(void) {
    /* ADR-0289 D5: i386 required for SETcc, BT*, BSF/BSR and SHLD/SHRD; i486 for
     * XADD/CMPXCHG/BSWAP and i686 for CMOVcc; BSWAP width 2 is rejected
     * before the gate. Profiles: 8086 (i8086), 386dx (i386), 486dx (i486),
     * pentium (i586), pentium-pro (i686), core2 (x86-64). */

    /* 8086 profile, 16-bit: every Phase 7 form raises EXEC_ERR_UD with zero
     * state change; 0F C8 (BSWAP width 2) stays UNSUPPORTED, while 66 0F C8
     * (BSWAP EAX, width 4) raises EXEC_ERR_UD since BUG-097 / TC-561. */
    {
        static const uint8_t c_setcc[] = {0x0F, 0x90, 0xC0};
        static const uint8_t c_setmem[] = {0x0F, 0x94, 0x07};
        static const uint8_t c_cmov[] = {0x0F, 0x44, 0xC3};
        static const uint8_t c_bt[] = {0x0F, 0xA3, 0xC8};
        static const uint8_t c_bts[] = {0x0F, 0xAB, 0x07};
        static const uint8_t c_btr[] = {0x0F, 0xB3, 0xF2};
        static const uint8_t c_btc[] = {0x0F, 0xBB, 0xC8};
        static const uint8_t c_btimm[] = {0x0F, 0xBA, 0xE0, 0x03};
        static const uint8_t c_bsf[] = {0x0F, 0xBC, 0xC3};
        static const uint8_t c_bsr[] = {0x0F, 0xBD, 0x14};
        static const uint8_t c_shld[] = {0x0F, 0xA4, 0xD8, 0x03};
        static const uint8_t c_shrd[] = {0x0F, 0xAD, 0xD8};
        static const uint8_t c_xadd8[] = {0x0F, 0xC0, 0xD8};
        static const uint8_t c_xadd[] = {0x0F, 0xC1, 0xD8};
        static const uint8_t c_cmp8[] = {0x0F, 0xB0, 0xD8};
        static const uint8_t c_cmp[] = {0x0F, 0xB1, 0xD8};
        static const uint8_t c_bswap16[] = {0x0F, 0xC8};
        static const uint8_t c_bswap66[] = {0x66, 0x0F, 0xC8};
        phase7_gate_case("8086", 16, c_setcc, sizeof c_setcc, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_setmem, sizeof c_setmem, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_cmov, sizeof c_cmov, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_bt, sizeof c_bt, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_bts, sizeof c_bts, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_btr, sizeof c_btr, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_btc, sizeof c_btc, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_btimm, sizeof c_btimm, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_bsf, sizeof c_bsf, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_bsr, sizeof c_bsr, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_shld, sizeof c_shld, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_shrd, sizeof c_shrd, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_xadd8, sizeof c_xadd8, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_xadd, sizeof c_xadd, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_cmp8, sizeof c_cmp8, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_cmp, sizeof c_cmp, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, c_bswap16, sizeof c_bswap16, EXEC_ERR_UNSUPPORTED);
        phase7_gate_case("8086", 16, c_bswap66, sizeof c_bswap66, EXEC_ERR_UD);
    }
    /* 386dx profile, 16-bit: i386 forms execute, i486/i686 forms raise #UD;
     * BSWAP width 2 stays UNSUPPORTED before the gate. */
    {
        static const uint8_t c_setcc[] = {0x0F, 0x90, 0xC0};
        static const uint8_t c_bt[] = {0x0F, 0xA3, 0xC8};
        static const uint8_t c_btimm[] = {0x0F, 0xBA, 0xE0, 0x03};
        static const uint8_t c_bsf[] = {0x0F, 0xBC, 0xC3};
        static const uint8_t c_shld[] = {0x0F, 0xA4, 0xD8, 0x03};
        static const uint8_t c_shrd[] = {0x0F, 0xAD, 0xD8};
        static const uint8_t c_cmov[] = {0x0F, 0x44, 0xC3};
        static const uint8_t c_xadd8[] = {0x0F, 0xC0, 0xD8};
        static const uint8_t c_xadd[] = {0x0F, 0xC1, 0xD8};
        static const uint8_t c_cmp8[] = {0x0F, 0xB0, 0xD8};
        static const uint8_t c_cmp[] = {0x0F, 0xB1, 0xD8};
        static const uint8_t c_bswap16[] = {0x0F, 0xC8};
        phase7_gate_case("386dx", 16, c_setcc, sizeof c_setcc, EXEC_OK);
        phase7_gate_case("386dx", 16, c_bt, sizeof c_bt, EXEC_OK);
        phase7_gate_case("386dx", 16, c_btimm, sizeof c_btimm, EXEC_OK);
        phase7_gate_case("386dx", 16, c_bsf, sizeof c_bsf, EXEC_OK);
        phase7_gate_case("386dx", 16, c_shld, sizeof c_shld, EXEC_OK);
        phase7_gate_case("386dx", 16, c_shrd, sizeof c_shrd, EXEC_OK);
        phase7_gate_case("386dx", 16, c_cmov, sizeof c_cmov, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, c_xadd8, sizeof c_xadd8, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, c_xadd, sizeof c_xadd, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, c_cmp8, sizeof c_cmp8, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, c_cmp, sizeof c_cmp, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, c_bswap16, sizeof c_bswap16, EXEC_ERR_UNSUPPORTED);
    }
    /* 386dx profile, 32-bit: i386 forms execute; XADD/CMPXCHG/BSWAP raise
     * #UD (i486 missing); CMOVcc raises #UD (i686 missing). */
    {
        static const uint8_t c_setcc[] = {0x0F, 0x90, 0xC0};
        static const uint8_t c_bt[] = {0x0F, 0xA3, 0xC8};
        static const uint8_t c_shld[] = {0x0F, 0xA4, 0xD8, 0x03};
        static const uint8_t c_cmov[] = {0x0F, 0x44, 0xC3};
        static const uint8_t c_xadd8[] = {0x0F, 0xC0, 0xD8};
        static const uint8_t c_cmp[] = {0x0F, 0xB1, 0xD8};
        static const uint8_t c_bswap[] = {0x0F, 0xC8};
        phase7_gate_case("386dx", 32, c_setcc, sizeof c_setcc, EXEC_OK);
        phase7_gate_case("386dx", 32, c_bt, sizeof c_bt, EXEC_OK);
        phase7_gate_case("386dx", 32, c_shld, sizeof c_shld, EXEC_OK);
        phase7_gate_case("386dx", 32, c_cmov, sizeof c_cmov, EXEC_ERR_UD);
        phase7_gate_case("386dx", 32, c_xadd8, sizeof c_xadd8, EXEC_ERR_UD);
        phase7_gate_case("386dx", 32, c_cmp, sizeof c_cmp, EXEC_ERR_UD);
        phase7_gate_case("386dx", 32, c_bswap, sizeof c_bswap, EXEC_ERR_UD);
    }
    /* 486dx profile: i386/i486 forms execute; CMOVcc still raises #UD. */
    {
        static const uint8_t c_cmov[] = {0x0F, 0x44, 0xC3};
        static const uint8_t c_xadd[] = {0x0F, 0xC1, 0xD8};
        static const uint8_t c_cmp[] = {0x0F, 0xB1, 0xD8};
        static const uint8_t c_bswap32[] = {0x0F, 0xC8};
        static const uint8_t c_bswap16[] = {0x0F, 0xC8};
        phase7_gate_case("486dx", 16, c_xadd, sizeof c_xadd, EXEC_OK);
        phase7_gate_case("486dx", 16, c_cmp, sizeof c_cmp, EXEC_OK);
        phase7_gate_case("486dx", 16, c_cmov, sizeof c_cmov, EXEC_ERR_UD);
        phase7_gate_case("486dx", 16, c_bswap16, sizeof c_bswap16, EXEC_ERR_UNSUPPORTED);
        phase7_gate_case("486dx", 32, c_xadd, sizeof c_xadd, EXEC_OK);
        phase7_gate_case("486dx", 32, c_cmp, sizeof c_cmp, EXEC_OK);
        phase7_gate_case("486dx", 32, c_bswap32, sizeof c_bswap32, EXEC_OK);
        phase7_gate_case("486dx", 32, c_cmov, sizeof c_cmov, EXEC_ERR_UD);
    }
    /* i586 without i686: k5 lacks i686 so CMOVcc raises #UD while BSWAP
     * executes. Note the "pentium" profile in cpus.dat lists cx8 (whose
     * parent is i686), so its feature closure contains i686 and CMOVcc is
     * allowed there; k5 isolates the i586-only boundary. pentium-pro (i686)
     * executes every Phase 7 form; core2 executes the 64-bit forms. */
    {
        static const uint8_t c_cmov[] = {0x0F, 0x44, 0xC3};
        static const uint8_t c_cmovmem[] = {0x0F, 0x45, 0x0E}; /* cmovnz ecx, [esi] */
        static const uint8_t c_bswap[] = {0x0F, 0xC8};
        static const uint8_t c_shld[] = {0x0F, 0xA4, 0xD8, 0x03};
        static const uint8_t c_cmov64[] = {0x48, 0x0F, 0x44, 0xC3};
        static const uint8_t c_shld64[] = {0x48, 0x0F, 0xA4, 0xD8, 0x03};
        static const uint8_t c_bswap64[] = {0x48, 0x0F, 0xC8};
        phase7_gate_case("k5", 32, c_cmov, sizeof c_cmov, EXEC_ERR_UD);
        phase7_gate_case("k5", 32, c_bswap, sizeof c_bswap, EXEC_OK);
        phase7_gate_case("pentium", 32, c_cmov, sizeof c_cmov, EXEC_OK);
        phase7_gate_case("pentium", 32, c_bswap, sizeof c_bswap, EXEC_OK);
        phase7_gate_case("pentium-pro", 32, c_cmov, sizeof c_cmov, EXEC_OK);
        phase7_gate_case("pentium-pro", 32, c_cmovmem, sizeof c_cmovmem, EXEC_OK);
        phase7_gate_case("pentium-pro", 32, c_shld, sizeof c_shld, EXEC_OK);
        phase7_gate_case("pentium-pro", 32, c_bswap, sizeof c_bswap, EXEC_OK);
        phase7_gate_case("core2", 64, c_cmov64, sizeof c_cmov64, EXEC_OK);
        phase7_gate_case("core2", 64, c_shld64, sizeof c_shld64, EXEC_OK);
        phase7_gate_case("core2", 64, c_bswap64, sizeof c_bswap64, EXEC_OK);
    }
    /* Gate precedence: the gate runs right after the second opcode byte, so
     * on a too-old profile missing ModRM/immediate bytes still return #UD;
     * on a profile with the key the same bytes return EXEC_ERR_TRUNCATED. */
    {
        static const uint8_t no_rm_set[] = {0x0F, 0x90};
        static const uint8_t no_rm_cmov[] = {0x0F, 0x44};
        static const uint8_t no_rm_bt[] = {0x0F, 0xA3};
        static const uint8_t no_imm_ba[] = {0x0F, 0xBA, 0xE0};
        static const uint8_t no_imm_shld[] = {0x0F, 0xA4, 0xD8};
        static const uint8_t no_rm_xadd[] = {0x0F, 0xC1};
        static const uint8_t no_rm_cmp[] = {0x0F, 0xB0};
        phase7_gate_case("8086", 16, no_rm_set, sizeof no_rm_set, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, no_rm_cmov, sizeof no_rm_cmov, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, no_rm_bt, sizeof no_rm_bt, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, no_imm_ba, sizeof no_imm_ba, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, no_imm_shld, sizeof no_imm_shld, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, no_rm_xadd, sizeof no_rm_xadd, EXEC_ERR_UD);
        phase7_gate_case("8086", 16, no_rm_cmp, sizeof no_rm_cmp, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, no_rm_set, sizeof no_rm_set, EXEC_ERR_TRUNCATED);
        phase7_gate_case("386dx", 16, no_rm_bt, sizeof no_rm_bt, EXEC_ERR_TRUNCATED);
        phase7_gate_case("386dx", 16, no_imm_ba, sizeof no_imm_ba, EXEC_ERR_TRUNCATED);
        phase7_gate_case("386dx", 16, no_imm_shld, sizeof no_imm_shld, EXEC_ERR_TRUNCATED);
        phase7_gate_case("386dx", 16, no_rm_cmov, sizeof no_rm_cmov, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, no_rm_xadd, sizeof no_rm_xadd, EXEC_ERR_UD);
        phase7_gate_case("386dx", 16, no_rm_cmp, sizeof no_rm_cmp, EXEC_ERR_UD);
        phase7_gate_case("486dx", 16, no_rm_xadd, sizeof no_rm_xadd, EXEC_ERR_TRUNCATED);
        phase7_gate_case("486dx", 16, no_rm_cmp, sizeof no_rm_cmp, EXEC_ERR_TRUNCATED);
        phase7_gate_case("486dx", 16, no_rm_cmov, sizeof no_rm_cmov, EXEC_ERR_UD);
        phase7_gate_case("386dx", 32, no_rm_xadd, sizeof no_rm_xadd, EXEC_ERR_UD);
    }
    /* Segmented 16-bit + 8086 profile: a gated Phase 7 form delivers vector 6
     * through the IVT (faulting IP = 0x0100), commits the 6-byte frame,
     * leaves counters at zero and never consults the trap hook. */
    {
        static const uint8_t code[] = {0x0F, 0xA3, 0xC8}; /* bt ax, cx */
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("8086");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341; /* IF | TF | ZF | CF */
        g_seg_mem[0x18] = 0x00;
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00;
        g_seg_mem[0x1B] = 0x20;
        for (int i = 0; i < 6; i++) {
            g_seg_mem[0x2FFF2 + i] = 0xFF;
        }
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1; /* #UD never consults the trap hook */
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(tl.calls, 0);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_cpu.seg[0], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00); /* faulting IP = 0x0100 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41);
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
        CHECK_I64(wl.n, 6);
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(g_cpu.step_data_bytes, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    /* Segmented 16-bit + 386dx profile: the same bytes execute. */
    {
        static const uint8_t code[] = {0x0F, 0xA3, 0xC8};
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("386dx");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.gpr[EXEC_AX] = 0x0004;
        g_cpu.gpr[EXEC_CX] = 2;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_CF)) != 0);
        CHECK_I64(g_cpu.ip, 0x0103);
    }
}

/* --- TC-483 / ADR-0290 Phase 8: LOCK prefix, CMPXCHG8B/16B, RDRAND/RDSEED --- */

static void phase8_unsupported(int bits, const uint8_t *code, size_t n) {
    setup_bits(bits, 0x100, code, n);
    g_cpu.gpr[EXEC_BX] = 0x2000;
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_CX] = 0x5678;
    g_cpu.gpr[EXEC_DX] = 0x9ABC;
    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
}

static void phase8_truncated(int bits, const uint8_t *code, size_t n) {
    setup_bits(bits, 0x100, code, n);
    ExecCpu before = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
}

static void phase8_gate_case(const char *profile_name, int bits, const uint8_t *code, size_t n,
                             ExecResult expect) {
    phase7_gate_case(profile_name, bits, code, n, expect);
}

/* Locked vs unlocked form: identical registers, flags, IP, counters, write log
 * and memory (ADR-0290 D2 rule 2). */
static void phase8_lock_pair(int bits, const uint8_t *locked, size_t nl, const uint8_t *unlocked,
                             size_t nu, uint64_t bxv, uint64_t axv, uint64_t cxv,
                             const uint8_t *mem_init, size_t mem_n, uint64_t mem_base) {
    uint64_t gpr_l[EXEC_GPR_COUNT], gpr_u[EXEC_GPR_COUNT];
    uint16_t flags_l = 0, flags_u = 0;
    uint64_t insn_l = 0, insn_u = 0, cyc_l = 0, cyc_u = 0;
    ExecWriteLog wl_l = {0}, wl_u = {0};
    uint8_t mem_l[16], mem_u[16];
    size_t mn = mem_n ? mem_n : 1;

    for (int pass = 0; pass < 2; pass++) {
        setup_bits(bits, 0x100, pass == 0 ? locked : unlocked, pass == 0 ? nl : nu);
        g_cpu.gpr[EXEC_BX] = bxv;
        g_cpu.gpr[EXEC_AX] = axv;
        g_cpu.gpr[EXEC_CX] = cxv;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF));
        if (mem_n) {
            memcpy(&g_mem[mem_base], mem_init, mem_n);
        }
        ExecWriteLog *wl = pass == 0 ? &wl_l : &wl_u;
        memset(wl, 0, sizeof *wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        if (pass == 0) {
            memcpy(gpr_l, g_cpu.gpr, sizeof gpr_l);
            flags_l = (uint16_t)g_cpu.flags;
            insn_l = exec_insn_count(&g_cpu);
            cyc_l = exec_cycle_count(&g_cpu);
            memcpy(mem_l, &g_mem[mem_base], mn);
        } else {
            memcpy(gpr_u, g_cpu.gpr, sizeof gpr_u);
            flags_u = (uint16_t)g_cpu.flags;
            insn_u = exec_insn_count(&g_cpu);
            cyc_u = exec_cycle_count(&g_cpu);
            memcpy(mem_u, &g_mem[mem_base], mn);
        }
    }
    CHECK(memcmp(gpr_l, gpr_u, sizeof gpr_l) == 0);
    CHECK_I64(flags_l, flags_u);
    CHECK_I64(insn_l, insn_u);
    CHECK_I64(cyc_l, cyc_u);
    CHECK_I64(wl_l.n, wl_u.n);
    if (wl_l.n == wl_u.n && wl_l.n <= 16) {
        for (int i = 0; i < wl_l.n; i++) {
            CHECK_I64(wl_l.addr[i], wl_u.addr[i]);
            CHECK_I64(wl_l.old_b[i], wl_u.old_b[i]);
            CHECK_I64(wl_l.new_b[i], wl_u.new_b[i]);
        }
    }
    CHECK(memcmp(mem_l, mem_u, mn) == 0);
}

static void phase8_lock(void) {
    /* ADR-0290 D2: LOCK (F0) is a single-threaded ordering hint accepted only
     * on the lockable memory forms already in the whitelist; byte sequences
     * from ADR-0290 §6 (NASM 3.02 verified 2026-12-29). */
    static const uint8_t w5[2] = {0x05, 0x00};
    static const uint8_t w0[2] = {0x00, 0x00};
    static const uint8_t wff[2] = {0xFF, 0xFF};
    static const uint8_t wb8[2] = {0x08, 0x00};
    static const uint8_t wb20[2] = {0x20, 0x00};
    static const uint8_t w1234[2] = {0x34, 0x12};
    static const uint8_t w1235[2] = {0x35, 0x12};
    static const uint8_t w1[2] = {0x01, 0x00};
    static const uint8_t w5_32[4] = {0x05, 0x00, 0x00, 0x00};
    static const uint8_t w0_32[4] = {0x00, 0x00, 0x00, 0x00};
    static const uint8_t wff_32[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    static const uint8_t wb8_32[4] = {0x08, 0x00, 0x00, 0x00};
    static const uint8_t wb20_32[4] = {0x20, 0x00, 0x00, 0x00};
    static const uint8_t w11_32[4] = {0x11, 0x11, 0x11, 0x11};
    static const uint8_t w1_32[4] = {0x01, 0x00, 0x00, 0x00};
    static const uint8_t w5_64[8] = {0x05, 0, 0, 0, 0, 0, 0, 0};
    static const uint8_t w0_64[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    static const uint8_t wff_64[8] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    static const uint8_t w11_64[8] = {0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11};

    /* 16-bit locked forms: explicit values for lock xadd [bx], ax
     * (F0 0F C1 07): mem 5 + AX 3 -> mem 8, AX 5, cycle 1+2+2 = 5. */
    {
        static const uint8_t code[] = {0xF0, 0x0F, 0xC1, 0x07};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_AX] = 3;
        g_mem[0x2000] = 5;
        g_mem[0x2001] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2000], 8);
        CHECK_I64(g_mem[0x2001], 0);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 5);
        CHECK_I64(exec_cycle_count(&g_cpu), 5);
        CHECK_I64(g_cpu.ip, 0x104);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xC1, 0x07};
        static const uint8_t ul[] = {0x0F, 0xC1, 0x07};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 3, 5, w5, sizeof w5, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xB1, 0x07};
        static const uint8_t ul[] = {0x0F, 0xB1, 0x07};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0x1234, 0x9999, w1234,
                         sizeof w1234, 0x2000);
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0x1234, 0x9999, w1235,
                         sizeof w1235, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xAB, 0x07};
        static const uint8_t ul[] = {0x0F, 0xAB, 0x07};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 3, 0, w0, sizeof w0, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xBA, 0x37, 0x03};
        static const uint8_t ul[] = {0x0F, 0xBA, 0x37, 0x03};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wb8, sizeof wb8, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xBA, 0x3F, 0x05};
        static const uint8_t ul[] = {0x0F, 0xBA, 0x3F, 0x05};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wb20, sizeof wb20, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x83, 0x07, 0x01};
        static const uint8_t ul[] = {0x83, 0x07, 0x01};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wff, sizeof wff, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x11, 0x07};
        static const uint8_t ul[] = {0x11, 0x07};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 1, 0, wff, sizeof wff, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xFF, 0x07};
        static const uint8_t ul[] = {0xFF, 0x07};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wff, sizeof wff, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xFE, 0x0F};
        static const uint8_t ul[] = {0xFE, 0x0F};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w1, sizeof w1, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xF7, 0x1F};
        static const uint8_t ul[] = {0xF7, 0x1F};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w5, sizeof w5, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xF7, 0x17};
        static const uint8_t ul[] = {0xF7, 0x17};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w5, sizeof w5, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x87, 0x07};
        static const uint8_t ul[] = {0x87, 0x07};
        phase8_lock_pair(16, lk, sizeof lk, ul, sizeof ul, 0x2000, 0x1234, 0, w1234, sizeof w1234,
                         0x2000);
    }

    /* 32-bit locked forms (ADR-0290 §6 byte list). */
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xC1, 0x0B};
        static const uint8_t ul[] = {0x0F, 0xC1, 0x0B};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 1, 3, w5_32, sizeof w5_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xB1, 0x0B};
        static const uint8_t ul[] = {0x0F, 0xB1, 0x0B};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0x11111111, 0x22222222, w11_32,
                         sizeof w11_32, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xAB, 0x03};
        static const uint8_t ul[] = {0x0F, 0xAB, 0x03};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 3, 0, w0_32, sizeof w0_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xBA, 0x33, 0x03};
        static const uint8_t ul[] = {0x0F, 0xBA, 0x33, 0x03};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wb8_32, sizeof wb8_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x0F, 0xBA, 0x3B, 0x05};
        static const uint8_t ul[] = {0x0F, 0xBA, 0x3B, 0x05};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w0_32, sizeof w0_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x83, 0x03, 0x01};
        static const uint8_t ul[] = {0x83, 0x03, 0x01};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wff_32, sizeof wff_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x11, 0x0B};
        static const uint8_t ul[] = {0x11, 0x0B};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 1, 1, wff_32, sizeof wff_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xFF, 0x03};
        static const uint8_t ul[] = {0xFF, 0x03};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wff_32, sizeof wff_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xFE, 0x0B};
        static const uint8_t ul[] = {0xFE, 0x0B};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w1_32, sizeof w1_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xF7, 0x1B};
        static const uint8_t ul[] = {0xF7, 0x1B};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w5_32, sizeof w5_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xF7, 0x13};
        static const uint8_t ul[] = {0xF7, 0x13};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w5_32, sizeof w5_32,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x87, 0x03};
        static const uint8_t ul[] = {0x87, 0x03};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0x11223344, 0, w11_32,
                         sizeof w11_32, 0x2000);
    }
    {
        /* F0 0F B1 51 04: lock cmpxchg [ecx+4], edx (base ECX = 0x2000). */
        static const uint8_t lk[] = {0xF0, 0x0F, 0xB1, 0x51, 0x04};
        static const uint8_t ul[] = {0x0F, 0xB1, 0x51, 0x04};
        static const uint8_t m1234[4] = {0x34, 0x12, 0x00, 0x00};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0, 0x1234, 0x2000, m1234, sizeof m1234,
                         0x2004);
    }

    /* 64-bit locked forms (ADR-0290 §6 byte list). */
    {
        static const uint8_t lk[] = {0xF0, 0x48, 0x0F, 0xC1, 0x0B};
        static const uint8_t ul[] = {0x48, 0x0F, 0xC1, 0x0B};
        phase8_lock_pair(64, lk, sizeof lk, ul, sizeof ul, 0x2000, 1, 3, w5_64, sizeof w5_64,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x48, 0x0F, 0xB1, 0x0B};
        static const uint8_t ul[] = {0x48, 0x0F, 0xB1, 0x0B};
        phase8_lock_pair(64, lk, sizeof lk, ul, sizeof ul, 0x2000, 0x1111111122222222ULL,
                         0x3333333344444444ULL, w11_64, sizeof w11_64, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x48, 0x0F, 0xAB, 0x03};
        static const uint8_t ul[] = {0x48, 0x0F, 0xAB, 0x03};
        phase8_lock_pair(64, lk, sizeof lk, ul, sizeof ul, 0x2000, 40, 0, w0_64, sizeof w0_64,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x48, 0x0F, 0xBA, 0x3B, 0x05};
        static const uint8_t ul[] = {0x48, 0x0F, 0xBA, 0x3B, 0x05};
        phase8_lock_pair(64, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w0_64, sizeof w0_64,
                         0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0x48, 0xFF, 0x03};
        static const uint8_t ul[] = {0x48, 0xFF, 0x03};
        phase8_lock_pair(64, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, wff_64, sizeof wff_64,
                         0x2000);
    }
    {
        /* F0 48 0F B1 51 08: lock cmpxchg [rcx+8], rdx (base RCX = 0x2000). */
        static const uint8_t lk[] = {0xF0, 0x48, 0x0F, 0xB1, 0x51, 0x08};
        static const uint8_t ul[] = {0x48, 0x0F, 0xB1, 0x51, 0x08};
        static const uint8_t m1234[8] = {0x34, 0x12, 0, 0, 0, 0, 0, 0};
        phase8_lock_pair(64, lk, sizeof lk, ul, sizeof ul, 0, 0x1234, 0x2000, m1234, sizeof m1234,
                         0x2008);
    }

    /* Prefix order and repetition: F0 is accepted in any prefix position and
     * repeated F0 is harmless (ADR-0290 D2 rule 1). */
    {
        static const uint8_t lk1[] = {0x66, 0xF0, 0x0F, 0xC1, 0x0B};
        static const uint8_t lk2[] = {0xF0, 0x66, 0x0F, 0xC1, 0x0B};
        static const uint8_t ul[] = {0x66, 0x0F, 0xC1, 0x0B};
        phase8_lock_pair(32, lk1, sizeof lk1, ul, sizeof ul, 0x2000, 0, 3, w5, sizeof w5, 0x2000);
        phase8_lock_pair(32, lk2, sizeof lk2, ul, sizeof ul, 0x2000, 0, 3, w5, sizeof w5, 0x2000);
    }
    {
        static const uint8_t lk[] = {0xF0, 0xF0, 0x83, 0x03, 0x01};
        static const uint8_t ul[] = {0x83, 0x03, 0x01};
        phase8_lock_pair(32, lk, sizeof lk, ul, sizeof ul, 0x2000, 0, 0, w5_32, sizeof w5_32,
                         0x2000);
    }
    {
        static const uint8_t lk1[] = {0x48, 0xF0, 0x0F, 0xC1, 0x0B};
        static const uint8_t lk2[] = {0xF0, 0x48, 0x0F, 0xC1, 0x0B};
        static const uint8_t ul[] = {0x48, 0x0F, 0xC1, 0x0B};
        phase8_lock_pair(64, lk1, sizeof lk1, ul, sizeof ul, 0x2000, 1, 3, w5_64, sizeof w5_64,
                         0x2000);
        phase8_lock_pair(64, lk2, sizeof lk2, ul, sizeof ul, 0x2000, 1, 3, w5_64, sizeof w5_64,
                         0x2000);
    }

    /* Rejections: non-lockable opcode, register destination, non-whitelisted
     * group sub-opcode, RDRAND under LOCK, and LOCK + REP (ADR-0290 D2 rules
     * 4-5). Zero state change on every rejection. */
    {
        static const uint8_t c_lock_nop[] = {0xF0, 0x90};
        static const uint8_t c_lock_mov[] = {0xF0, 0x89, 0x07};
        static const uint8_t c_lock_add_reg[] = {0xF0, 0x01, 0xD8};
        static const uint8_t c_lock_add_rm_reg[] = {0xF0, 0x02, 0x07};
        static const uint8_t c_lock_or_reg[] = {0xF0, 0x09, 0xD8};
        static const uint8_t c_lock_cmp_imm[] = {0xF0, 0x80, 0x3F, 0x01};
        static const uint8_t c_lock_test_imm[] = {0xF0, 0xF6, 0x07, 0x01};
        static const uint8_t c_lock_mul[] = {0xF0, 0xF7, 0x27};
        static const uint8_t c_lock_test_imm16[] = {0xF0, 0xF7, 0x07, 0x01, 0x00};
        static const uint8_t c_lock_xchg_reg[] = {0xF0, 0x87, 0xC0};
        static const uint8_t c_lock_bt[] = {0xF0, 0x0F, 0xA3, 0xC8};
        static const uint8_t c_lock_bts_reg[] = {0xF0, 0x0F, 0xAB, 0xC8};
        static const uint8_t c_lock_bt_imm[] = {0xF0, 0x0F, 0xBA, 0xE0, 0x03};
        static const uint8_t c_lock_bts_imm_reg[] = {0xF0, 0x0F, 0xBA, 0xE8, 0x03};
        static const uint8_t c_lock_xadd_reg[] = {0xF0, 0x0F, 0xC0, 0xD8};
        static const uint8_t c_lock_cmpx_reg[] = {0xF0, 0x0F, 0xB0, 0xD8};
        phase8_unsupported(16, c_lock_nop, sizeof c_lock_nop);
        phase8_unsupported(16, c_lock_mov, sizeof c_lock_mov);
        phase8_unsupported(16, c_lock_add_reg, sizeof c_lock_add_reg);
        phase8_unsupported(16, c_lock_add_rm_reg, sizeof c_lock_add_rm_reg);
        phase8_unsupported(16, c_lock_or_reg, sizeof c_lock_or_reg);
        phase8_unsupported(16, c_lock_cmp_imm, sizeof c_lock_cmp_imm);
        phase8_unsupported(16, c_lock_test_imm, sizeof c_lock_test_imm);
        phase8_unsupported(16, c_lock_mul, sizeof c_lock_mul);
        phase8_unsupported(16, c_lock_test_imm16, sizeof c_lock_test_imm16);
        phase8_unsupported(16, c_lock_xchg_reg, sizeof c_lock_xchg_reg);
        phase8_unsupported(16, c_lock_bt, sizeof c_lock_bt);
        phase8_unsupported(16, c_lock_bts_reg, sizeof c_lock_bts_reg);
        phase8_unsupported(16, c_lock_bt_imm, sizeof c_lock_bt_imm);
        phase8_unsupported(16, c_lock_bts_imm_reg, sizeof c_lock_bts_imm_reg);
        phase8_unsupported(16, c_lock_xadd_reg, sizeof c_lock_xadd_reg);
        phase8_unsupported(16, c_lock_cmpx_reg, sizeof c_lock_cmpx_reg);
    }
    {
        static const uint8_t c_lock_xadd_reg[] = {0xF0, 0x0F, 0xC1, 0xD8};
        static const uint8_t c_lock_cmpx_reg[] = {0xF0, 0x0F, 0xB1, 0xD8};
        static const uint8_t c_lock_rdrand[] = {0xF0, 0x0F, 0xC7, 0xF0};
        static const uint8_t c_lock_rdseed[] = {0xF0, 0x0F, 0xC7, 0xF8};
        static const uint8_t c_lock_cmpx8_reg[] = {0xF0, 0x0F, 0xC7, 0xC8};
        static const uint8_t c_lock_rep_movsb[] = {0xF0, 0xF3, 0xA4};
        static const uint8_t c_rep_lock_movsb[] = {0xF3, 0xF0, 0xA4};
        phase8_unsupported(32, c_lock_xadd_reg, sizeof c_lock_xadd_reg);
        phase8_unsupported(32, c_lock_cmpx_reg, sizeof c_lock_cmpx_reg);
        phase8_unsupported(32, c_lock_rdrand, sizeof c_lock_rdrand);
        phase8_unsupported(32, c_lock_rdseed, sizeof c_lock_rdseed);
        phase8_unsupported(32, c_lock_cmpx8_reg, sizeof c_lock_cmpx8_reg);
        phase8_unsupported(32, c_lock_rep_movsb, sizeof c_lock_rep_movsb);
        phase8_unsupported(32, c_rep_lock_movsb, sizeof c_rep_lock_movsb);
        /* 66 F0 0F C7 08 is lock cmpxchg8b [eax] (word prefix ignored) and is
         * accepted; 66 prefix alone does not change the 8-byte operand. */
        static const uint8_t c_lock_cmpx8_66[] = {0x66, 0xF0, 0x0F, 0xC7, 0x08};
        setup_bits(32, 0x100, c_lock_cmpx8_66, sizeof c_lock_cmpx8_66);
        g_cpu.gpr[EXEC_AX] = 0x2000;
        g_cpu.gpr[EXEC_BX] = 0x22222222;
        g_cpu.gpr[EXEC_CX] = 0x44444444;
        g_cpu.gpr[EXEC_DX] = 0x33333333;
        /* EAX is also the replacement low dword: 0x00002000. */
        static const uint8_t m16[8] = {0x00, 0x20, 0x00, 0x00, 0x33, 0x33, 0x33, 0x33};
        memcpy(&g_mem[0x2000], m16, sizeof m16);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
    }
    {
        /* LOCK at end of image: prefix consumed, opcode byte missing ->
         * EXEC_ERR_TRUNCATED (ADR-0290 D2 rule 4). */
        static const uint8_t c_f0[] = {0xF0};
        static const uint8_t c_f0_0f[] = {0xF0, 0x0F};
        static const uint8_t c_f0_f3[] = {0xF0, 0xF3};
        phase8_truncated(16, c_f0, sizeof c_f0);
        phase8_truncated(32, c_f0, sizeof c_f0);
        phase8_truncated(64, c_f0, sizeof c_f0);
        phase8_truncated(16, c_f0_0f, sizeof c_f0_0f);
        phase8_truncated(16, c_f0_f3, sizeof c_f0_f3);
    }
}

static void phase8_cmpxchg(void) {
    /* ADR-0290 D3: CMPXCHG8B (0F C7 /1) and CMPXCHG16B (REX.W). SDM Vol.2
     * CMPXCHG8B/CMPXCHG16B; encodings verified 2026-12-29. */
    static const uint8_t init8[8] = {0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55};
    uint16_t arith =
        (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_OF));

    /* 32-bit CMPXCHG8B equal (0F C7 0B = cmpxchg8b [ebx]): EDX:EAX match ->
     * ZF=1, ECX:EBX written (EBX is also the base 0x2000, so the low
     * replacement dword is 0x00002000), other flags unchanged, cycle
     * 1+8+8 = 17, 8-byte write log. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0B};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.gpr[EXEC_DX] = 0x55667788;
        g_cpu.gpr[EXEC_CX] = 0x99AABBCC;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.flags = arith;
        memcpy(&g_mem[0x2000], init8, sizeof init8);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        static const uint8_t want[8] = {0x00, 0x20, 0x00, 0x00, 0xCC, 0xBB, 0xAA, 0x99};
        CHECK(memcmp(&g_mem[0x2000], want, sizeof want) == 0);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11223344);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x55667788);
        CHECK_I64(g_cpu.flags, arith | fl(EXEC_F_ZF));
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
        CHECK_I64(wl.n, 8);
        if (wl.n == 8) {
            CHECK_I64(wl.addr[0], 0x2000);
            CHECK_I64(wl.old_b[0], 0x44);
            CHECK_I64(wl.new_b[0], 0x00);
            CHECK_I64(wl.addr[7], 0x2007);
            CHECK_I64(wl.old_b[7], 0x55);
            CHECK_I64(wl.new_b[7], 0x99);
        }
    }
    /* Mismatch: ZF=0, EDX:EAX <- m64, memory untouched, no write callback,
     * cycle 1+8 = 9. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0B};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.gpr[EXEC_DX] = 0x55667789;
        g_cpu.gpr[EXEC_CX] = 0x99AABBCC;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.flags = arith;
        memcpy(&g_mem[0x2000], init8, sizeof init8);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(memcmp(&g_mem[0x2000], init8, sizeof init8) == 0);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11223344);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x55667788);
        CHECK_I64(g_cpu.flags, arith);
        CHECK_I64(exec_cycle_count(&g_cpu), 9);
        CHECK_I64(wl.n, 0);
    }
    /* Locked CMPXCHG8B equal (F0 0F C7 0B): same results and cycle 17. */
    {
        static const uint8_t code[] = {0xF0, 0x0F, 0xC7, 0x0B};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.gpr[EXEC_DX] = 0x55667788;
        g_cpu.gpr[EXEC_CX] = 0x99AABBCC;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        memcpy(&g_mem[0x2000], init8, sizeof init8);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        static const uint8_t want[8] = {0x00, 0x20, 0x00, 0x00, 0xCC, 0xBB, 0xAA, 0x99};
        CHECK(memcmp(&g_mem[0x2000], want, sizeof want) == 0);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
        CHECK_I64(g_cpu.ip, 0x104);
    }
    /* 64-bit mode without REX.W is still CMPXCHG8B; mismatch loads EDX:EAX
     * with 32-bit writes that keep the upper 32 bits of RDX:RAX. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0B};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xAAAA000011223344ULL;
        g_cpu.gpr[EXEC_DX] = 0xBBBB000055667789ULL;
        g_cpu.gpr[EXEC_CX] = 0x99AABBCC;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        static const uint8_t m[8] = {0xEF, 0xBE, 0xAD, 0xDE, 0x78, 0x56, 0x34, 0x12};
        memcpy(&g_mem[0x2000], m, sizeof m);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x00000000DEADBEEFULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0x0000000012345678ULL);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
        CHECK(memcmp(&g_mem[0x2000], m, sizeof m) == 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 9);
    }
    /* 16-bit CMPXCHG8B (0F C7 0F = cmpxchg8b [bx]): equal path writes
     * ECX:EBX; cycle 17. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0F};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.gpr[EXEC_DX] = 0x55667788;
        g_cpu.gpr[EXEC_CX] = 0x99AABBCC;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        memcpy(&g_mem[0x2000], init8, sizeof init8);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        static const uint8_t want[8] = {0x00, 0x20, 0x00, 0x00, 0xCC, 0xBB, 0xAA, 0x99};
        CHECK(memcmp(&g_mem[0x2000], want, sizeof want) == 0);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* 66 prefix in 32-bit mode does not change the 8-byte operand
     * (66 0F C7 0B = cmpxchg8b [ebx], mismatch path). */
    {
        static const uint8_t code[] = {0x66, 0x0F, 0xC7, 0x0B};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11111111;
        g_cpu.gpr[EXEC_DX] = 0x22222222;
        g_cpu.gpr[EXEC_CX] = 0x99999999;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        static const uint8_t m[8] = {0x33, 0x33, 0x33, 0x33, 0x44, 0x44, 0x44, 0x44};
        memcpy(&g_mem[0x2000], m, sizeof m);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x33333333);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x44444444);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
        CHECK(memcmp(&g_mem[0x2000], m, sizeof m) == 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 9);
    }
    /* 64-bit CMPXCHG16B equal (48 0F C7 0B = cmpxchg16b [rbx]): RDX:RAX
     * match -> ZF=1, RCX:RBX written; cycle 1+16+16 = 33, 16-byte log. */
    {
        static const uint8_t code[] = {0x48, 0x0F, 0xC7, 0x0B};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1111111122222222ULL;
        g_cpu.gpr[EXEC_DX] = 0x3333333344444444ULL;
        g_cpu.gpr[EXEC_CX] = 0x5555555566666666ULL;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF));
        static const uint8_t m[16] = {0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11,
                                      0x44, 0x44, 0x44, 0x44, 0x33, 0x33, 0x33, 0x33};
        memcpy(&g_mem[0x2000], m, sizeof m);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        static const uint8_t want[16] = {0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                         0x66, 0x66, 0x66, 0x66, 0x55, 0x55, 0x55, 0x55};
        CHECK(memcmp(&g_mem[0x2000], want, sizeof want) == 0);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_ZF));
        CHECK_I64(exec_cycle_count(&g_cpu), 33);
        CHECK_I64(wl.n, 16);
        if (wl.n == 16) {
            CHECK_I64(wl.addr[0], 0x2000);
            CHECK_I64(wl.old_b[0], 0x22);
            CHECK_I64(wl.new_b[0], 0x00);
            CHECK_I64(wl.addr[15], 0x200F);
            CHECK_I64(wl.old_b[15], 0x33);
            CHECK_I64(wl.new_b[15], 0x55);
        }
    }
    /* CMPXCHG16B mismatch: RDX:RAX <- m128, memory unchanged, cycle 17. */
    {
        static const uint8_t code[] = {0x48, 0x0F, 0xC7, 0x0B};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_DX] = 2;
        g_cpu.gpr[EXEC_CX] = 3;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        static const uint8_t m[16] = {0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA, 0xAA,
                                      0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB, 0xBB};
        memcpy(&g_mem[0x2000], m, sizeof m);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xAAAAAAAAAAAAAAAAULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0xBBBBBBBBBBBBBBBBULL);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) == 0);
        CHECK(memcmp(&g_mem[0x2000], m, sizeof m) == 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
        CHECK_I64(wl.n, 0);
    }
    /* Locked CMPXCHG16B equal (F0 48 0F C7 0B) and REX.B base (49 0F C7 0B
     * = cmpxchg16b [r11]). */
    {
        static const uint8_t lk[] = {0xF0, 0x48, 0x0F, 0xC7, 0x0B};
        setup_bits(64, 0x100, lk, sizeof lk);
        g_cpu.gpr[EXEC_AX] = 0x1111111122222222ULL;
        g_cpu.gpr[EXEC_DX] = 0x3333333344444444ULL;
        g_cpu.gpr[EXEC_CX] = 0x5555555566666666ULL;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        static const uint8_t m[16] = {0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11,
                                      0x44, 0x44, 0x44, 0x44, 0x33, 0x33, 0x33, 0x33};
        memcpy(&g_mem[0x2000], m, sizeof m);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 33);
        CHECK_I64(g_cpu.ip, 0x105);

        static const uint8_t rexb[] = {0x49, 0x0F, 0xC7, 0x0B};
        setup_bits(64, 0x100, rexb, sizeof rexb);
        g_cpu.gpr[EXEC_AX] = 0x1111111122222222ULL;
        g_cpu.gpr[EXEC_DX] = 0x3333333344444444ULL;
        g_cpu.gpr[EXEC_CX] = 0x5555555566666666ULL;
        g_cpu.gpr[EXEC_BX] = 0x2000; /* replacement low qword */
        g_cpu.gpr[11] = 0x2100;      /* REX.B extends rm=3 to r11 (base) */
        memcpy(&g_mem[0x2100], m, sizeof m);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
        static const uint8_t want[16] = {0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                         0x66, 0x66, 0x66, 0x66, 0x55, 0x55, 0x55, 0x55};
        CHECK(memcmp(&g_mem[0x2100], want, sizeof want) == 0);
        CHECK_I64(g_mem[0x2000], 0); /* base is r11, not RBX */
        CHECK_I64(g_mem[0x200F], 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 33);
    }
    /* Rejections and truncation. */
    {
        static const uint8_t c_reg[] = {0x0F, 0xC7, 0xC8};
        static const uint8_t c_0[] = {0x0F, 0xC7, 0xC0};
        static const uint8_t c_2[] = {0x0F, 0xC7, 0xD0};
        static const uint8_t c_rexr[] = {0x44, 0x0F, 0xC7, 0x0B};
        static const uint8_t c_norm[] = {0x0F, 0xC7};
        phase8_unsupported(32, c_reg, sizeof c_reg);
        phase8_unsupported(32, c_0, sizeof c_0);
        phase8_unsupported(32, c_2, sizeof c_2);
        phase8_unsupported(64, c_rexr, sizeof c_rexr);
        phase8_truncated(16, c_norm, sizeof c_norm);
        phase8_truncated(32, c_norm, sizeof c_norm);
        phase8_truncated(64, c_norm, sizeof c_norm);
    }
    /* Bounds: an 8/16-byte operand crossing mem_size returns EXEC_ERR_MEM_RANGE
     * with full rollback (ADR-0290 D3 rule 6). */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0F};
        setup_flat_mem(16, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0xFFFC;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_DX] = 2;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    {
        static const uint8_t code[] = {0x48, 0x0F, 0xC7, 0x0B};
        setup_flat_mem(64, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0xFFF8;
        g_cpu.gpr[EXEC_AX] = 1;
        g_cpu.gpr[EXEC_DX] = 2;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
}

static void phase8_rdrand(void) {
    /* ADR-0290 D4: RDRAND (0F C7 /6) and RDSEED (0F C7 /7); always succeed
     * (CF=1, OF/SF/ZF/AF/PF=0) with the deterministic SplitMix64-style mix of
     * (snap_ip, insn_count, cycle_count, 0xC7, reg) masked to md.width.
     * Expected values computed from the ADR-0290 D4 rule 3 formula. */
    uint16_t all_flags =
        (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_PF) | fl(EXEC_F_AF) | fl(EXEC_F_ZF) | fl(EXEC_F_SF) |
                   fl(EXEC_F_TF) | fl(EXEC_F_IF) | fl(EXEC_F_DF) | fl(EXEC_F_OF));
    uint16_t after_flags =
        (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_TF) | fl(EXEC_F_IF) | fl(EXEC_F_DF));

    /* 32-bit rdrand eax (0F C7 F0): 0x73ABB1E1; flags CF=1, PF/AF/ZF/SF/OF=0,
     * TF/IF/DF preserved; cycle 1. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0xF0};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = all_flags;
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x73ABB1E1);
        CHECK_I64(g_cpu.flags, after_flags);
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(exec_insn_count(&g_cpu), 1);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
        /* Deterministic replay: reset and re-step yields the same value. */
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = all_flags;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x73ABB1E1);
    }
    /* 32-bit rdseed eax (0F C7 F8): 0x0A41B299. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0xF8};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = all_flags;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0A41B299);
        CHECK_I64(g_cpu.flags, after_flags);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* 16-bit rdrand ax (0F C7 F0): 0xB1E1; upper bits of the AX slot kept. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0xF0};
        setup(0x100, code, sizeof code);
        g_cpu.flags = all_flags;
        g_cpu.gpr[EXEC_AX] = 0x12340000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234B1E1);
        CHECK_I64(g_cpu.flags, after_flags);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* 16-bit rdseed ax (0F C7 F8): 0xB299. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0xF8};
        setup(0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12340000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234B299);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* 64-bit rdrand rax (48 0F C7 F0): 0xF5D4A78173ABB1E1; rdseed rax
     * (48 0F C7 F8): 0x9B7E9DAE0A41B299. */
    {
        static const uint8_t rd[] = {0x48, 0x0F, 0xC7, 0xF0};
        static const uint8_t rs[] = {0x48, 0x0F, 0xC7, 0xF8};
        setup_bits(64, 0x100, rd, sizeof rd);
        g_cpu.flags = all_flags;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xF5D4A78173ABB1E1ULL);
        CHECK_I64(g_cpu.flags, after_flags);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);

        setup_bits(64, 0x100, rs, sizeof rs);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x9B7E9DAE0A41B299ULL);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* 66 prefix selects 16-bit operand size in 32-bit mode: 66 0F C7 F0
     * yields 0xB1E1 and keeps the upper bits of the slot. */
    {
        static const uint8_t code[] = {0x66, 0x0F, 0xC7, 0xF0};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12340000;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234B1E1);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }
    /* REX.B extends the destination (41 0F C7 F0 = rdrand r8d): 0x73ABB1E1
     * written at width 4, upper 32 bits of r8 zero-extended (ADR-0300), RAX untouched. */
    {
        static const uint8_t code[] = {0x41, 0x0F, 0xC7, 0xF0};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[8] = 0xFFFFFFFF00000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[8] == 0x0000000073ABB1E1ULL);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
    }
    /* Counters and IP feed the value: NOP then rdrand at 0x101 with
     * insn_count=1, cycle_count=1 -> 0xE8B106D7; rdseed -> 0x11BDFF6C. */
    {
        static const uint8_t rd[] = {0x90, 0x0F, 0xC7, 0xF0};
        static const uint8_t rs[] = {0x90, 0x0F, 0xC7, 0xF8};
        setup_bits(32, 0x100, rd, sizeof rd);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xE8B106D7);
        CHECK_I64(exec_insn_count(&g_cpu), 2);
        CHECK_I64(exec_cycle_count(&g_cpu), 2);

        setup_bits(32, 0x100, rs, sizeof rs);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11BDFF6C);
    }
    /* Two consecutive RDRANDs at different IPs/counters differ: second at
     * 0x103 with insn_count=1, cycle_count=1 -> 0xC7BEA3A1. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0xF0, 0x0F, 0xC7, 0xF0};
        setup_bits(32, 0x100, code, sizeof code);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x73ABB1E1);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xC7BEA3A1);
    }
    /* Rejections: memory operand, REX.R, other /reg values; zero state
     * change. */
    {
        static const uint8_t c_mem_rd[] = {0x0F, 0xC7, 0x30};
        static const uint8_t c_mem_rs[] = {0x0F, 0xC7, 0x38};
        static const uint8_t c_0[] = {0x0F, 0xC7, 0xC0};
        static const uint8_t c_2[] = {0x0F, 0xC7, 0xD0};
        static const uint8_t c_5[] = {0x0F, 0xC7, 0xE8};
        static const uint8_t c_rexr[] = {0x44, 0x0F, 0xC7, 0xF0};
        static const uint8_t c_mem_rd64[] = {0x48, 0x0F, 0xC7, 0x30};
        phase8_unsupported(32, c_mem_rd, sizeof c_mem_rd);
        phase8_unsupported(32, c_mem_rs, sizeof c_mem_rs);
        phase8_unsupported(32, c_0, sizeof c_0);
        phase8_unsupported(32, c_2, sizeof c_2);
        phase8_unsupported(32, c_5, sizeof c_5);
        phase8_unsupported(64, c_rexr, sizeof c_rexr);
        phase8_unsupported(64, c_mem_rd64, sizeof c_mem_rd64);
    }
    /* Missing ModRM is EXEC_ERR_TRUNCATED on every mode; a missing disp32
     * after ModRM is truncated too (no profile). */
    {
        static const uint8_t c_norm[] = {0x0F, 0xC7};
        static const uint8_t c_disp[] = {0x0F, 0xC7, 0xB0};
        phase8_truncated(16, c_norm, sizeof c_norm);
        phase8_truncated(32, c_norm, sizeof c_norm);
        phase8_truncated(64, c_norm, sizeof c_norm);
        phase8_truncated(32, c_disp, sizeof c_disp);
    }
}

static void phase8_profile_gating(void) {
    /* ADR-0290 D5: CPU_FEAT_CX8 for CMPXCHG8B, CPU_FEAT_CX16 for CMPXCHG16B,
     * CPU_FEAT_RDRAND for RDRAND, CPU_FEAT_RDSEED for RDSEED. Profiles from
     * tools/cpus.dat: 486dx/k5 lack cx8; pentium/pentium-pro have cx8 but
     * lack cx16/rdrand/rdseed; sandybridge has x86-64/cx16/xsave but lacks
     * rdrand; ivybridge adds rdrand; haswell has rdrand but lacks rdseed;
     * broadwell has rdseed. */
    static const uint8_t c_cmpx8_16[] = {0x0F, 0xC7, 0x0F};
    static const uint8_t c_cmpx8_32[] = {0x0F, 0xC7, 0x0B};
    static const uint8_t c_cmpx16_64[] = {0x48, 0x0F, 0xC7, 0x0B};
    static const uint8_t c_rdrand_16[] = {0x0F, 0xC7, 0xF0};
    static const uint8_t c_rdseed_16[] = {0x0F, 0xC7, 0xF8};
    static const uint8_t c_rdrand_32[] = {0x0F, 0xC7, 0xF0};
    static const uint8_t c_rdseed_32[] = {0x0F, 0xC7, 0xF8};
    static const uint8_t c_rdrand_64[] = {0x48, 0x0F, 0xC7, 0xF0};
    static const uint8_t c_rdseed_64[] = {0x48, 0x0F, 0xC7, 0xF8};
    static const uint8_t c_lock_xadd16[] = {0xF0, 0x0F, 0xC1, 0x07};
    static const uint8_t c_lock_xaddreg[] = {0xF0, 0x0F, 0xC1, 0xD8};
    static const uint8_t c_lock_xadd_norm[] = {0xF0, 0x0F, 0xC1};
    static const uint8_t c_lock_nop[] = {0xF0, 0x90};
    static const uint8_t c_lock_bt[] = {0xF0, 0x0F, 0xA3, 0xC8};
    static const uint8_t c_lock_cmpx8[] = {0xF0, 0x0F, 0xC7, 0x0F};
    static const uint8_t c_norm_cmpx8[] = {0x0F, 0xC7};
    static const uint8_t c_rdrand_disp[] = {0x0F, 0xC7, 0xB0};

    /* 8086: Phase 8 forms raise #UD after the lock predicate accepts the
     * opcode; non-lockable LOCK opcodes stay UNSUPPORTED (predicate runs
     * before any gate). */
    phase8_gate_case("8086", 16, c_lock_xadd16, sizeof c_lock_xadd16, EXEC_ERR_UD);
    phase8_gate_case("8086", 16, c_lock_nop, sizeof c_lock_nop, EXEC_ERR_UNSUPPORTED);
    phase8_gate_case("8086", 16, c_lock_bt, sizeof c_lock_bt, EXEC_ERR_UNSUPPORTED);
    phase8_gate_case("8086", 16, c_cmpx8_16, sizeof c_cmpx8_16, EXEC_ERR_UD);
    phase8_gate_case("8086", 16, c_rdrand_16, sizeof c_rdrand_16, EXEC_ERR_UD);

    /* 386dx: LOCK xadd memory form raises #UD (i486 missing); LOCK xadd
     * register form also raises #UD (gate before ModRM/mod check); missing
     * ModRM raises #UD. */
    phase8_gate_case("386dx", 16, c_lock_xadd16, sizeof c_lock_xadd16, EXEC_ERR_UD);
    phase8_gate_case("386dx", 16, c_lock_xaddreg, sizeof c_lock_xaddreg, EXEC_ERR_UD);
    phase8_gate_case("386dx", 16, c_lock_xadd_norm, sizeof c_lock_xadd_norm, EXEC_ERR_UD);

    /* 486dx: lacks cx8 -> CMPXCHG8B/16B and RDRAND/RDSEED raise #UD;
     * LOCK xadd executes (i486 present) while a register destination returns
     * UNSUPPORTED after decoding and a missing ModRM returns TRUNCATED. */
    phase8_gate_case("486dx", 16, c_cmpx8_16, sizeof c_cmpx8_16, EXEC_ERR_UD);
    phase8_gate_case("486dx", 16, c_lock_cmpx8, sizeof c_lock_cmpx8, EXEC_ERR_UD);
    phase8_gate_case("486dx", 16, c_rdrand_16, sizeof c_rdrand_16, EXEC_ERR_UD);
    phase8_gate_case("486dx", 16, c_rdseed_16, sizeof c_rdseed_16, EXEC_ERR_UD);
    phase8_gate_case("486dx", 16, c_lock_xadd16, sizeof c_lock_xadd16, EXEC_OK);
    phase8_gate_case("486dx", 16, c_lock_xaddreg, sizeof c_lock_xaddreg, EXEC_ERR_UNSUPPORTED);
    phase8_gate_case("486dx", 16, c_lock_xadd_norm, sizeof c_lock_xadd_norm, EXEC_ERR_TRUNCATED);
    phase8_gate_case("486dx", 32, c_cmpx8_32, sizeof c_cmpx8_32, EXEC_ERR_UD);
    phase8_gate_case("486dx", 32, c_rdrand_32, sizeof c_rdrand_32, EXEC_ERR_UD);
    phase8_gate_case("486dx", 32, c_rdseed_32, sizeof c_rdseed_32, EXEC_ERR_UD);

    /* k5 lacks cx8 too. */
    phase8_gate_case("k5", 32, c_cmpx8_32, sizeof c_cmpx8_32, EXEC_ERR_UD);
    phase8_gate_case("k5", 32, c_rdrand_32, sizeof c_rdrand_32, EXEC_ERR_UD);

    /* pentium/pentium-pro have cx8 (CMPXCHG8B executes) but lack cx16,
     * rdrand and rdseed. */
    phase8_gate_case("pentium", 16, c_cmpx8_16, sizeof c_cmpx8_16, EXEC_OK);
    phase8_gate_case("pentium", 16, c_rdrand_16, sizeof c_rdrand_16, EXEC_ERR_UD);
    phase8_gate_case("pentium", 16, c_rdseed_16, sizeof c_rdseed_16, EXEC_ERR_UD);
    phase8_gate_case("pentium", 32, c_cmpx8_32, sizeof c_cmpx8_32, EXEC_OK);
    phase8_gate_case("pentium", 32, c_rdrand_32, sizeof c_rdrand_32, EXEC_ERR_UD);
    phase8_gate_case("pentium-pro", 32, c_cmpx8_32, sizeof c_cmpx8_32, EXEC_OK);
    phase8_gate_case("pentium-pro", 32, c_rdrand_32, sizeof c_rdrand_32, EXEC_ERR_UD);
    phase8_gate_case("pentium", 64, c_cmpx16_64, sizeof c_cmpx16_64, EXEC_ERR_UD);

    /* 64-bit profiles: sandybridge has cx8/cx16 but no rdrand; ivybridge
     * adds rdrand but no rdseed; haswell has rdrand but no rdseed;
     * broadwell accepts all four. */
    phase8_gate_case("sandybridge", 64, c_cmpx8_32, sizeof c_cmpx8_32, EXEC_OK);
    phase8_gate_case("sandybridge", 64, c_cmpx16_64, sizeof c_cmpx16_64, EXEC_OK);
    phase8_gate_case("sandybridge", 64, c_rdrand_64, sizeof c_rdrand_64, EXEC_ERR_UD);
    phase8_gate_case("sandybridge", 64, c_rdseed_64, sizeof c_rdseed_64, EXEC_ERR_UD);
    phase8_gate_case("ivybridge", 64, c_cmpx16_64, sizeof c_cmpx16_64, EXEC_OK);
    phase8_gate_case("ivybridge", 64, c_rdrand_64, sizeof c_rdrand_64, EXEC_OK);
    phase8_gate_case("ivybridge", 64, c_rdseed_64, sizeof c_rdseed_64, EXEC_ERR_UD);
    phase8_gate_case("haswell", 64, c_rdrand_64, sizeof c_rdrand_64, EXEC_OK);
    phase8_gate_case("haswell", 64, c_rdseed_64, sizeof c_rdseed_64, EXEC_ERR_UD);
    phase8_gate_case("broadwell", 64, c_cmpx16_64, sizeof c_cmpx16_64, EXEC_OK);
    phase8_gate_case("broadwell", 64, c_rdrand_64, sizeof c_rdrand_64, EXEC_OK);
    phase8_gate_case("broadwell", 64, c_rdseed_64, sizeof c_rdseed_64, EXEC_OK);

    /* 0F C7 missing ModRM is TRUNCATED on every profile (form selector lives
     * in the ModRM reg field, ADR-0290 D4.2); after the ModRM byte the gate
     * precedes SIB/displacement decode. */
    phase8_gate_case("8086", 16, c_norm_cmpx8, sizeof c_norm_cmpx8, EXEC_ERR_TRUNCATED);
    phase8_gate_case("486dx", 16, c_norm_cmpx8, sizeof c_norm_cmpx8, EXEC_ERR_TRUNCATED);
    phase8_gate_case("pentium", 32, c_norm_cmpx8, sizeof c_norm_cmpx8, EXEC_ERR_TRUNCATED);
    phase8_gate_case("486dx", 32, c_rdrand_disp, sizeof c_rdrand_disp, EXEC_ERR_UD);
    phase8_gate_case("ivybridge", 32, c_rdrand_disp, sizeof c_rdrand_disp, EXEC_ERR_TRUNCATED);

    /* Segmented 16-bit + 486dx: gated CMPXCHG8B delivers vector 6 through the
     * IVT (faulting IP = 0x0100), commits the 6-byte frame, leaves counters
     * at zero and never consults the trap hook. */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0F}; /* cmpxchg8b [bx] */
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("486dx");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341; /* IF | TF | ZF | CF */
        g_seg_mem[0x18] = 0x00;
        g_seg_mem[0x19] = 0x30;
        g_seg_mem[0x1A] = 0x00;
        g_seg_mem[0x1B] = 0x20;
        for (int i = 0; i < 6; i++) {
            g_seg_mem[0x2FFF2 + i] = 0xFF;
        }
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1; /* #UD never consults the trap hook */
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(tl.calls, 0);
        CHECK_I64(g_cpu.ip, 0x3000);
        CHECK_I64(g_cpu.seg[0], 0x2000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00); /* faulting IP = 0x0100 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00);
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41);
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
        CHECK_I64(wl.n, 6);
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(g_cpu.step_data_bytes, 0);
        CHECK_I64(g_cpu.n_step_writes, 0);
    }
    /* Segmented 16-bit + pentium: CMPXCHG8B executes through the segmented
     * helpers with 16-bit offset wrap (BX = 0xFFFC wraps into offset 0..3). */
    {
        static const uint8_t code[] = {0x0F, 0xC7, 0x0F}; /* cmpxchg8b [bx] */
        setup_seg(0x10100, code, sizeof code, 1);
        g_cpu.profile = cpu_lookup("pentium");
        CHECK(g_cpu.profile != NULL);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[1] = 0x2000; /* DS */
        g_cpu.gpr[EXEC_BX] = 0xFFFC;
        g_cpu.gpr[EXEC_AX] = 0x11223344;
        g_cpu.gpr[EXEC_DX] = 0x55667788;
        g_cpu.gpr[EXEC_CX] = 0x99AABBCC;
        /* Low dword at 0x2FFFC..0x2FFFF, high dword wraps to 0x20000..3. */
        g_seg_mem[0x2FFFC] = 0x44;
        g_seg_mem[0x2FFFD] = 0x33;
        g_seg_mem[0x2FFFE] = 0x22;
        g_seg_mem[0x2FFFF] = 0x11;
        g_seg_mem[0x20000] = 0x88;
        g_seg_mem[0x20001] = 0x77;
        g_seg_mem[0x20002] = 0x66;
        g_seg_mem[0x20003] = 0x55;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK((g_cpu.flags & fl(EXEC_F_ZF)) != 0);
        /* ECX:EBX = 0x99AABBCC:0000FFFC written low then high. */
        CHECK_I64(g_seg_mem[0x2FFFC], 0xFC);
        CHECK_I64(g_seg_mem[0x2FFFD], 0xFF);
        CHECK_I64(g_seg_mem[0x2FFFE], 0x00);
        CHECK_I64(g_seg_mem[0x2FFFF], 0x00);
        CHECK_I64(g_seg_mem[0x20000], 0xCC);
        CHECK_I64(g_seg_mem[0x20001], 0xBB);
        CHECK_I64(g_seg_mem[0x20002], 0xAA);
        CHECK_I64(g_seg_mem[0x20003], 0x99);
        CHECK_I64(wl.n, 8);
        if (wl.n == 8) {
            CHECK_I64(wl.addr[0], 0x2FFFC);
            CHECK_I64(wl.old_b[0], 0x44);
            CHECK_I64(wl.new_b[0], 0xFC);
            CHECK_I64(wl.addr[4], 0x20000);
            CHECK_I64(wl.old_b[4], 0x88);
            CHECK_I64(wl.new_b[4], 0xCC);
        }
        CHECK_I64(exec_cycle_count(&g_cpu), 17);
        CHECK_I64(g_cpu.ip, 0x0103);
    }
}

/* --- TC-484 / ADR-0291 Slice A: RDTSC, RDTSCP, RDPMC, PAUSE, UD2 ------- */

static void phase9_timing(void) {
    /* RDTSC (0F 31): returns pre-step cycle_count in EDX:EAX (SDM Vol.2 RDTSC). */
    {
        static const uint8_t code[] = {0x0F, 0x31, 0x90, 0x0F, 0x31};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.flags = 0x0341;
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* pre-step cycle = 0 */
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
        CHECK_I64(g_cpu.flags, 0x0341);
        CHECK_I64(g_cpu.ip, 0x102);
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* NOP: cycle -> 2 */
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* pre-step cycle = 2 */
        CHECK_I64(g_cpu.gpr[EXEC_AX], 2);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 3);
    }
    /* 64-bit RDTSC zero-extends upper 32 bits of RAX/RDX (ADR-0300). */
    {
        static const uint8_t code[] = {0x48, 0x0F, 0x31}; /* REX.W ignored */
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.cycle_count = 0x123456789ABCDEF0ULL;
        g_cpu.gpr[EXEC_AX] = 0xAAAA555500000000ULL;
        g_cpu.gpr[EXEC_DX] = 0xBBBB666600000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x000000009ABCDEF0ULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0x0000000012345678ULL);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* 16-bit RDTSC (0F 31). */
    {
        static const uint8_t code[] = {0x0F, 0x31};
        setup(0x100, code, sizeof code);
        g_cpu.cycle_count = 0x0000000200000005ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 5);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 2);
        CHECK_I64(g_cpu.ip, 0x102);
    }
    /* RDTSCP (0F 01 F9): EDX:EAX = pre-step cycle_count, ECX = 0 (32-bit writes). */
    {
        static const uint8_t code[] = {0x0F, 0x01, 0xF9};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.cycle_count = 0x0000000700000011ULL;
        g_cpu.gpr[EXEC_AX] = 0x11110000FFFFFFFFULL;
        g_cpu.gpr[EXEC_DX] = 0x22220000FFFFFFFFULL;
        g_cpu.gpr[EXEC_CX] = 0x33330000DEADBEEFULL;
        g_cpu.flags = 0x0246;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000000000011ULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0x0000000000000007ULL);
        CHECK(g_cpu.gpr[EXEC_CX] == 0x0000000000000000ULL);
        CHECK_I64(g_cpu.flags, 0x0246);
        CHECK_I64(g_cpu.ip, 0x103);
    }
    /* RDPMC (0F 33): ECX=0 -> cycle_count, ECX=1 -> insn_count, else unsupported. */
    {
        static const uint8_t code[] = {0x0F, 0x33, 0x0F, 0x33, 0x0F, 0x33};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.cycle_count = 0x0000000300000020ULL;
        g_cpu.insn_count = 0x0000000100000009ULL;
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x20);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x03);
        g_cpu.gpr[EXEC_CX] = 1;
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* insn_count was incremented to 0x0A */
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x0A);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0x01);
        g_cpu.gpr[EXEC_CX] = 2;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* PAUSE (F3 90): no-op hint in 16/32/64-bit; F2 90 and F3 41 90 rejected. */
    {
        static const uint8_t p[] = {0xF3, 0x90};
        for (int b = 16; b <= 64; b *= 2) {
            setup_bits(b, 0x100, p, sizeof p);
            g_cpu.gpr[EXEC_AX] = 0x1234;
            g_cpu.flags = 0x0341;
            CHECK(exec_step(&g_cpu) == EXEC_OK);
            CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234);
            CHECK_I64(g_cpu.flags, 0x0341);
            CHECK_I64(g_cpu.ip, 0x102);
            CHECK_I64(exec_insn_count(&g_cpu), 1);
            CHECK_I64(exec_cycle_count(&g_cpu), 1);
        }
        static const uint8_t f3_rexw[] = {0xF3, 0x48, 0x90};
        setup_bits(64, 0x100, f3_rexw, sizeof f3_rexw);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x103);

        static const uint8_t f3_rexb[] = {0xF3, 0x41, 0x90}; /* XCHG r8d, eax + F3 */
        setup_bits(64, 0x100, f3_rexb, sizeof f3_rexb);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        static const uint8_t f0_pause[] = {0xF0, 0xF3, 0x90}; /* LOCK PAUSE rejected (AS169) */
        setup_bits(32, 0x100, f0_pause, sizeof f0_pause);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        static const uint8_t f0_rdtsc[] = {0xF0, 0x0F, 0x31}; /* LOCK RDTSC rejected (AS169) */
        setup_bits(32, 0x100, f0_rdtsc, sizeof f0_rdtsc);
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* UD2 (0F 0B): flat EXEC_ERR_UD unchanged; segmented 16-bit vector 6 EXEC_ERR_FAULT. */
    {
        static const uint8_t ud2[] = {0x0F, 0x0B};
        for (int b = 16; b <= 64; b *= 2) {
            setup_bits(b, 0x100, ud2, sizeof ud2);
            g_cpu.flags = 0x0341;
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
        setup_seg(0x10100, ud2, sizeof ud2, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_cpu.flags = 0x0341;
        /* IVT vector 6 at 0x0018 -> 3000:4000 */
        g_seg_mem[0x0018] = 0x00;
        g_seg_mem[0x0019] = 0x40;
        g_seg_mem[0x001A] = 0x00;
        g_seg_mem[0x001B] = 0x30;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.ip, 0x4000);
        CHECK_I64(g_cpu.gpr[EXEC_SP], 0xFFF2);
        CHECK_I64(g_cpu.flags, 0x0041); /* IF/TF cleared */
        CHECK_I64(exec_insn_count(&g_cpu), 0);
        CHECK_I64(exec_cycle_count(&g_cpu), 0);
        CHECK_I64(g_seg_mem[0x2FFF2], 0x00); /* pushed IP = 0x0100 */
        CHECK_I64(g_seg_mem[0x2FFF3], 0x01);
        CHECK_I64(g_seg_mem[0x2FFF4], 0x00); /* pushed CS = 0x1000 */
        CHECK_I64(g_seg_mem[0x2FFF5], 0x10);
        CHECK_I64(g_seg_mem[0x2FFF6], 0x41); /* pushed FLAGS = 0x0341 */
        CHECK_I64(g_seg_mem[0x2FFF7], 0x03);
    }
}

/* --- TC-484 / ADR-0291 Slice B: XGETBV, XSETBV, SYSENTER, SYSEXIT ------ */

static void phase9_system(void) {
    /* XGETBV (0F 01 D0): profile-derived XCR0; ECX != 0 unsupported. */
    {
        static const uint8_t xgetbv[] = {0x0F, 0x01, 0xD0};
        setup_bits(64, 0x100, xgetbv, sizeof xgetbv);
        g_cpu.gpr[EXEC_AX] = 0x55550000FFFFFFFFULL;
        g_cpu.gpr[EXEC_DX] = 0x66660000FFFFFFFFULL;
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* no profile -> 0xE7 */
        CHECK(g_cpu.gpr[EXEC_AX] == 0x00000000000000E7ULL);
        CHECK(g_cpu.gpr[EXEC_DX] == 0x0000000000000000ULL);
        CHECK_I64(g_cpu.ip, 0x103);

        setup_bits(64, 0x100, xgetbv, sizeof xgetbv);
        g_cpu.profile = cpu_lookup("sandybridge");
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x07);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);

        setup_bits(64, 0x100, xgetbv, sizeof xgetbv);
        g_cpu.profile = cpu_lookup("icelake");
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xE7);
        CHECK_I64(g_cpu.gpr[EXEC_DX], 0);

        setup_bits(32, 0x100, xgetbv, sizeof xgetbv);
        g_cpu.gpr[EXEC_CX] = 1;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* XSETBV (0F 01 D1): validated no-op; invalid ECX/value unsupported. */
    {
        static const uint8_t xsetbv[] = {0x0F, 0x01, 0xD1};
        static const uint32_t good_vals[] = {0x01, 0x03, 0x07, 0xE7};
        for (size_t i = 0; i < sizeof good_vals / sizeof good_vals[0]; i++) {
            setup_bits(64, 0x100, xsetbv, sizeof xsetbv);
            g_cpu.profile = cpu_lookup("icelake");
            g_cpu.gpr[EXEC_CX] = 0;
            g_cpu.gpr[EXEC_AX] = good_vals[i];
            g_cpu.gpr[EXEC_DX] = 0;
            CHECK(exec_step(&g_cpu) == EXEC_OK);
            CHECK_I64(g_cpu.ip, 0x103);
        }
        /* sandybridge supports up to 0x07, rejects 0xE7. */
        setup_bits(64, 0x100, xsetbv, sizeof xsetbv);
        g_cpu.profile = cpu_lookup("sandybridge");
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.gpr[EXEC_AX] = 0xE7;
        g_cpu.gpr[EXEC_DX] = 0;
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        /* Invalid XCR0 combinations and non-zero EDX/ECX. */
        static const uint32_t bad_vals[] = {0x00, 0x02, 0x05, 0x08, 0x23, 0x100};
        for (size_t i = 0; i < sizeof bad_vals / sizeof bad_vals[0]; i++) {
            setup_bits(32, 0x100, xsetbv, sizeof xsetbv);
            g_cpu.gpr[EXEC_CX] = 0;
            g_cpu.gpr[EXEC_AX] = bad_vals[i];
            g_cpu.gpr[EXEC_DX] = 0;
            before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
        setup_bits(32, 0x100, xsetbv, sizeof xsetbv);
        g_cpu.gpr[EXEC_CX] = 0;
        g_cpu.gpr[EXEC_AX] = 0x07;
        g_cpu.gpr[EXEC_DX] = 1; /* high bits outside mask */
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);

        setup_bits(32, 0x100, xsetbv, sizeof xsetbv);
        g_cpu.gpr[EXEC_CX] = 1;
        g_cpu.gpr[EXEC_AX] = 0x07;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }
    /* SYSENTER (0F 34) / SYSEXIT (0F 35): EXEC_TRAP_SYSCALL in all modes. */
    {
        static const uint8_t ops[2][2] = {{0x0F, 0x34}, {0x0F, 0x35}};
        for (int k = 0; k < 2; k++) {
            for (int b = 16; b <= 64; b *= 2) {
                setup_bits(b, 0x100, ops[k], 2);
                TrapLog tl;
                memset(&tl, 0, sizeof tl);
                tl.ret = 1;
                exec_set_trap_cb(&g_cpu, trap_stub, &tl);
                g_cpu.flags = 0x0341;
                CHECK(exec_step(&g_cpu) == EXEC_OK);
                CHECK_I64(tl.calls, 1);
                CHECK_I64(tl.kind, EXEC_TRAP_SYSCALL);
                CHECK_I64(tl.vector, 0);
                CHECK_I64(g_cpu.ip, 0x102);
                CHECK_I64(g_cpu.flags, 0x0341);

                /* Without hook (or ret == 0) -> EXEC_ERR_UNSUPPORTED unchanged. */
                setup_bits(b, 0x100, ops[k], 2);
                ExecCpu before = g_cpu;
                CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
                CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
            }
        }
    }
    /* Other 0F 01 forms stay unsupported on every profile; missing ModRM -> TRUNCATED. */
    {
        static const uint8_t other01[][3] = {
            {0x0F, 0x01, 0xC0}, /* ENCLV/other */
            {0x0F, 0x01, 0xD8}, /* VMRUN/other */
            {0x0F, 0x01, 0xF8}, /* SWAPGS */
            {0x0F, 0x01, 0xC8}  /* MONITOR (unsupported; SGDT implemented in ADR-0324 M2a) */
        };
        const CpuDef *profs[] = {NULL, cpu_lookup("8086"), cpu_lookup("icelake")};
        for (size_t p = 0; p < 3; p++) {
            int bits = (profs[p] && strcmp(profs[p]->name, "8086") == 0) ? 16 : 32;
            for (size_t i = 0; i < sizeof other01 / sizeof other01[0]; i++) {
                setup_bits(bits, 0x100, other01[i], 3);
                g_cpu.profile = profs[p];
                ExecCpu before = g_cpu;
                CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
                CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
            }
            static const uint8_t trunc01[] = {0x0F, 0x01};
            setup_bits(bits, 0x100, trunc01, sizeof trunc01);
            g_cpu.profile = profs[p];
            CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        }
        static const uint8_t f0_01[] = {0xF0, 0x0F, 0x01, 0xD0};
        setup_bits(32, 0x100, f0_01, sizeof f0_01);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        static const uint8_t rexr_01[] = {0x44, 0x0F, 0x01, 0xD0};
        setup_bits(64, 0x100, rexr_01, sizeof rexr_01);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        static const uint8_t rexb_01[] = {0x41, 0x0F, 0x01, 0xD0};
        setup_bits(64, 0x100, rexb_01, sizeof rexb_01);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    }
}

/* --- TC-484 / ADR-0291 Slice C: FXSAVE / FXRSTOR ----------------------- */

static void phase9_fxsr(void) {
    /* 32-bit FXSAVE [ebx] (0F AE 03) writes exact canonical 512-byte image. */
    {
        static const uint8_t code[] = {0x0F, 0xAE, 0x03};
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.flags = 0x0341;
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x103);
        CHECK_I64(g_cpu.flags, 0x0341);
        CHECK_I64(exec_cycle_count(&g_cpu), 513); /* 1 + 512 */
        CHECK_I64(wl.n, 7);                       /* 7 non-zero bytes changed from 0 */
        for (size_t i = 0; i < 512; i++) {
            uint8_t want = 0;
            if (i == 0) {
                want = 0x7F;
            } else if (i == 1) {
                want = 0x03;
            } else if (i == 4) {
                want = 0xFF;
            } else if (i == 24) {
                want = 0x80;
            } else if (i == 25) {
                want = 0x1F;
            } else if (i == 28 || i == 29) {
                want = 0xFF;
            }
            CHECK_I64(g_mem[0x2000 + i], want);
        }
    }
    /* 64-bit FXSAVE64 [rbx] (48 0F AE 03) and FXRSTOR64 [rbx] (48 0F AE 0B). */
    {
        static const uint8_t code[] = {0x48, 0x0F, 0xAE, 0x03, 0x48, 0x0F, 0xAE, 0x0B};
        setup_bits(64, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_BX] = 0x3000;
        memset(&g_mem[0x3000], 0xAA, 512);
        CHECK(exec_step(&g_cpu) == EXEC_OK); /* FXSAVE64 overwrites all 512 bytes */
        CHECK_I64(g_mem[0x3000], 0x7F);
        CHECK_I64(g_mem[0x3001], 0x03);
        CHECK_I64(g_mem[0x3002], 0x00);
        CHECK_I64(g_mem[0x3004], 0xFF);
        CHECK_I64(g_mem[0x3018], 0x80);
        CHECK_I64(g_mem[0x3019], 0x1F);
        CHECK_I64(g_mem[0x301C], 0xFF);
        CHECK_I64(g_mem[0x301D], 0xFF);
        CHECK_I64(g_mem[0x31FF], 0x00);
        CHECK_I64(exec_cycle_count(&g_cpu), 513);

        /* FXRSTOR64 reads 512 bytes (even all-zero), no state change. */
        memset(&g_mem[0x3000], 0, 512);
        g_cpu.flags = 0x0246;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x108);
        CHECK_I64(g_cpu.flags, 0x0246);
        CHECK_I64(exec_cycle_count(&g_cpu), 1026);
    }
    /* Bounds crossing mem_size -> EXEC_ERR_MEM_RANGE with full rollback & 0 callbacks. */
    {
        static const uint8_t fxsave[] = {0x0F, 0xAE, 0x03};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, fxsave, sizeof fxsave);
        g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE - 256; /* crosses 64 KiB boundary */
        memset(&g_mem[EXEC_MEM_SIZE - 256], 0x5A, 256);
        ExecWriteLog wl;
        memset(&wl, 0, sizeof wl);
        exec_set_mem_write_cb(&g_cpu, exec_write_log_cb, &wl);
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK_I64(wl.n, 0);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        CHECK_I64(g_mem[EXEC_MEM_SIZE - 256], 0x5A);

        static const uint8_t fxrstor[] = {0x0F, 0xAE, 0x0B};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, fxrstor, sizeof fxrstor);
        g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE - 256;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    }
    /* Segmented 16-bit FXSAVE [bx] (0F AE 07) wraps 16-bit offset cleanly. */
    {
        static const uint8_t fxsave16[] = {0x0F, 0xAE, 0x07};
        setup_seg(0x10100, fxsave16, sizeof fxsave16, 1);
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[1] = 0x2000;       /* DS */
        g_cpu.gpr[EXEC_BX] = 0xFFE0; /* wraps at 0xFFFF -> 0x0000 */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0x2FFE0], 0x7F);
        CHECK_I64(g_seg_mem[0x2FFE1], 0x03);
        CHECK_I64(g_seg_mem[0x2FFE4], 0xFF);
        CHECK_I64(g_seg_mem[0x2FFF8], 0x80);
        CHECK_I64(g_seg_mem[0x2FFF9], 0x1F);
        CHECK_I64(g_seg_mem[0x2FFFC], 0xFF);
        CHECK_I64(g_seg_mem[0x2FFFD], 0xFF);
        CHECK_I64(exec_cycle_count(&g_cpu), 513);
    }
    /* Register operand rejected after gate; other 0F AE forms rejected before gate. */
    {
        static const uint8_t reg_op[] = {0x0F, 0xAE, 0xC0}; /* mod=3, /0 */
        setup_bits(32, 0x100, reg_op, sizeof reg_op);
        g_cpu.profile = cpu_lookup("pentium2");
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

        setup_bits(32, 0x100, reg_op, sizeof reg_op);
        g_cpu.profile = cpu_lookup("pentium"); /* lacks fxsr -> #UD before mod==3 check */
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

        /* Non-Phase-9/10 0F AE forms stay rejected before any gate (ADR-0292 D2). */
        static const uint8_t other_ae[][3] = {
            {0x0F, 0xAE, 0x23}, /* XSAVE /4 */
            {0x0F, 0xAE, 0xD0}, /* mod=3 /2 */
            {0x0F, 0xAE, 0xD8}, /* mod=3 /3 */
            {0x0F, 0xAE, 0xE9}, /* mod=3 /5 rm=1 */
            {0x0F, 0xAE, 0xF1}, /* mod=3 /6 rm=1 */
            {0x0F, 0xAE, 0xF9}  /* mod=3 /7 rm=1 */
        };
        const CpuDef *profs[] = {NULL, cpu_lookup("8086"), cpu_lookup("pentium2")};
        for (size_t p = 0; p < 3; p++) {
            int bits = (profs[p] && strcmp(profs[p]->name, "8086") == 0) ? 16 : 32;
            for (size_t i = 0; i < sizeof other_ae / sizeof other_ae[0]; i++) {
                setup_bits(bits, 0x100, other_ae[i], 3);
                g_cpu.profile = profs[p];
                CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
            }
            static const uint8_t trunc_ae[] = {0x0F, 0xAE};
            setup_bits(bits, 0x100, trunc_ae, sizeof trunc_ae);
            g_cpu.profile = profs[p];
            CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        }
        static const uint8_t rexr_ae[] = {0x44, 0x0F, 0xAE, 0x03};
        setup_bits(64, 0x100, rexr_ae, sizeof rexr_ae);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        static const uint8_t f0_ae[] = {0xF0, 0x0F, 0xAE, 0x03};
        setup_bits(32, 0x100, f0_ae, sizeof f0_ae);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    }
}

/* --- TC-484 / ADR-0291 Profile Gating Matrix --------------------------- */

static void phase9_profile_gating(void) {
    /* Table mirrors ADR-0291 D5 rule 3 across CPU models (16-bit mode so every
     * profile passes the mode-baseline gate). */
    static const struct {
        const char *prof;
        int rdtsc;
        int rdtscp;
        int rdpmc;
        int pause;
        int xgetbv;
        int sysenter;
        int fxsave;
    } cases[] = {
        {"8086", 0, 0, 0, 0, 0, 0, 0},     {"386dx", 0, 0, 0, 0, 0, 0, 0},
        {"486dx", 0, 0, 0, 0, 0, 0, 0},    {"k5", 1, 0, 0, 0, 0, 0, 0},
        {"pentium", 1, 0, 1, 0, 0, 1, 0},  {"pentium2", 1, 0, 1, 0, 0, 1, 1},
        {"pentium3", 1, 0, 1, 0, 0, 1, 1}, {"pentium4", 1, 0, 1, 1, 0, 1, 1},
        {"athlon", 1, 0, 1, 0, 0, 1, 1},   {"sandybridge", 1, 1, 1, 1, 1, 1, 1},
        {"icelake", 1, 1, 1, 1, 1, 1, 1},  {NULL, 1, 1, 1, 1, 1, 1, 1},
    };
    static const uint8_t b_rdtsc[] = {0x0F, 0x31};
    static const uint8_t b_rdtscp[] = {0x0F, 0x01, 0xF9};
    static const uint8_t b_rdpmc[] = {0x0F, 0x33};
    static const uint8_t b_pause[] = {0xF3, 0x90};
    static const uint8_t b_xgetbv[] = {0x0F, 0x01, 0xD0};
    static const uint8_t b_sysenter[] = {0x0F, 0x34};
    static const uint8_t b_fxsave[] = {0x0F, 0xAE, 0x07};
    static const uint8_t b_ud2[] = {0x0F, 0x0B};

    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const CpuDef *prof = cases[i].prof ? cpu_lookup(cases[i].prof) : NULL;
        CHECK(cases[i].prof == NULL || prof != NULL);

        setup(0x100, b_rdtsc, sizeof b_rdtsc);
        g_cpu.profile = prof;
        CHECK(exec_step(&g_cpu) == (cases[i].rdtsc ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_rdtscp, sizeof b_rdtscp);
        g_cpu.profile = prof;
        CHECK(exec_step(&g_cpu) == (cases[i].rdtscp ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_rdpmc, sizeof b_rdpmc);
        g_cpu.profile = prof;
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == (cases[i].rdpmc ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_pause, sizeof b_pause);
        g_cpu.profile = prof;
        CHECK(exec_step(&g_cpu) == (cases[i].pause ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_xgetbv, sizeof b_xgetbv);
        g_cpu.profile = prof;
        g_cpu.gpr[EXEC_CX] = 0;
        CHECK(exec_step(&g_cpu) == (cases[i].xgetbv ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_sysenter, sizeof b_sysenter);
        g_cpu.profile = prof;
        TrapLog tl;
        memset(&tl, 0, sizeof tl);
        tl.ret = 1;
        exec_set_trap_cb(&g_cpu, trap_stub, &tl);
        CHECK(exec_step(&g_cpu) == (cases[i].sysenter ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_fxsave, sizeof b_fxsave);
        g_cpu.profile = prof;
        g_cpu.gpr[EXEC_BX] = 0x2000;
        CHECK(exec_step(&g_cpu) == (cases[i].fxsave ? EXEC_OK : EXEC_ERR_UD));

        setup(0x100, b_ud2, sizeof b_ud2);
        g_cpu.profile = prof;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    }

    /* Segmented 16-bit vector-6 delivery on gated forms (RDTSC on 486dx, PAUSE on pentium3). */
    {
        static const uint8_t rdtsc[] = {0x0F, 0x31};
        setup_seg(0x10100, rdtsc, sizeof rdtsc, 1);
        g_cpu.profile = cpu_lookup("486dx");
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_seg_mem[0x0018] = 0x00;
        g_seg_mem[0x0019] = 0x50;
        g_seg_mem[0x001A] = 0x00;
        g_seg_mem[0x001B] = 0x30;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.seg[0], 0x3000);
        CHECK_I64(g_cpu.ip, 0x5000);
        CHECK_I64(exec_insn_count(&g_cpu), 0);

        static const uint8_t pause[] = {0xF3, 0x90};
        setup_seg(0x10100, pause, sizeof pause, 1);
        g_cpu.profile = cpu_lookup("pentium3");
        g_cpu.seg[0] = 0x1000;
        g_cpu.seg[3] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0xFFF8;
        g_seg_mem[0x0018] = 0x34;
        g_seg_mem[0x0019] = 0x12;
        g_seg_mem[0x001A] = 0x00;
        g_seg_mem[0x001B] = 0x40;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
        CHECK_I64(g_cpu.seg[0], 0x4000);
        CHECK_I64(g_cpu.ip, 0x1234);
    }

    /* Gate fires before memory bounds check on FXSAVE (pentium -> #UD, pentium4 -> MEM_RANGE). */
    {
        static const uint8_t fxsave[] = {0x0F, 0xAE, 0x03};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, fxsave, sizeof fxsave);
        g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE - 256;
        g_cpu.profile = cpu_lookup("pentium");
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

        g_cpu.profile = cpu_lookup("pentium4");
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    }
}

static void phase10_0fae(void) {
    /* LFENCE (0F AE E8), MFENCE (0F AE F0), SFENCE (0F AE F8) in 16/32/64-bit modes. */
    static const uint8_t fences[] = {0x0F, 0xAE, 0xE8, 0x0F, 0xAE, 0xF0, 0x0F, 0xAE, 0xF8};
    const int modes[3] = {16, 32, 64};
    for (int m = 0; m < 3; m++) {
        setup_flat_mem(modes[m], 0x100, g_mem, EXEC_MEM_SIZE, fences, sizeof fences);
        g_cpu.flags = 0x202u | EXEC_F_CF | EXEC_F_ZF | EXEC_F_SF | EXEC_F_OF;
        uint64_t saved_f = g_cpu.flags;
        for (int i = 0; i < 3; i++) {
            CHECK(exec_step(&g_cpu) == EXEC_OK);
            CHECK_I64(g_cpu.flags, saved_f);
        }
        CHECK_I64(g_cpu.ip, 0x109u);
        CHECK_I64(g_cpu.cycle_count, 3u);
    }

    /* CLFLUSH [ebx] (0F AE 3B): no-op with bounds check. */
    {
        static const uint8_t clflush[] = {0x0F, 0xAE, 0x3B};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clflush, sizeof clflush);
        g_cpu.gpr[EXEC_BX] = 0x400;
        g_mem[0x400] = 0x5A;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x400], 0x5Au);
        CHECK_I64(g_cpu.cycle_count, 1u);

        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clflush, sizeof clflush);
        g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    }

    /* STMXCSR [ebx] (0F AE 1B) writes 0x00001F80; LDMXCSR [ebx] (0F AE 13) reads 4 bytes. */
    {
        static const uint8_t mxcsr_ops[] = {0x0F, 0xAE, 0x1B, 0x0F, 0xAE, 0x13};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mxcsr_ops, sizeof mxcsr_ops);
        g_cpu.gpr[EXEC_BX] = 0x500;
        g_cpu.flags = 0x202u | EXEC_F_CF;
        memset(g_mem + 0x500, 0xAA, 4);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x500], 0x80u);
        CHECK_I64(g_mem[0x501], 0x1Fu);
        CHECK_I64(g_mem[0x502], 0x00u);
        CHECK_I64(g_mem[0x503], 0x00u);
        CHECK_I64(g_cpu.cycle_count, 5u);
        CHECK_I64(g_cpu.flags, 0x202u | EXEC_F_CF);

        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.cycle_count, 10u);

        /* Bounds check on STMXCSR / LDMXCSR. */
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mxcsr_ops, sizeof mxcsr_ops);
        g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE - 2;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    }

    /* Rejections: rm!=0 on fences, /4, mod==3 on LDMXCSR/STMXCSR, REX.R, LOCK. */
    {
        static const uint8_t bad_rm[] = {0x0F, 0xAE, 0xE9};
        static const uint8_t bad_reg4[] = {0x0F, 0xAE, 0x23};
        static const uint8_t bad_mod3_ld[] = {0x0F, 0xAE, 0xD0};
        static const uint8_t bad_mod3_st[] = {0x0F, 0xAE, 0xD8};
        static const uint8_t bad_rexr[] = {0x44, 0x0F, 0xAE, 0xE8};
        static const uint8_t bad_lock[] = {0xF0, 0x0F, 0xAE, 0xE8};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_rm, sizeof bad_rm);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_reg4, sizeof bad_reg4);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_mod3_ld, sizeof bad_mod3_ld);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_mod3_st, sizeof bad_mod3_st);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bad_rexr, sizeof bad_rexr);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_lock, sizeof bad_lock);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    }
}

static void phase10_bitmanip(void) {
    /* POPCNT eax, ebx (F3 0F B8 C3) */
    {
        static const uint8_t popcnt32[] = {0xF3, 0x0F, 0xB8, 0xC3};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, popcnt32, sizeof popcnt32);
        g_cpu.gpr[EXEC_BX] = 0xF0F00F0Fu;
        g_cpu.flags =
            0x202u | EXEC_F_CF | EXEC_F_OF | EXEC_F_SF | EXEC_F_ZF | EXEC_F_AF | EXEC_F_PF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 16u);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_OF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_AF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_PF), 0);

        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, popcnt32, sizeof popcnt32);
        g_cpu.gpr[EXEC_BX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0u);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);
    }

    /* 64-bit POPCNT rax, rbx (F3 48 0F B8 C3) and 32-bit upper-half preservation. */
    {
        static const uint8_t popcnt64[] = {0xF3, 0x48, 0x0F, 0xB8, 0xC3};
        static const uint8_t popcnt32[] = {0xF3, 0x0F, 0xB8, 0xC3};
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, popcnt64, sizeof popcnt64);
        g_cpu.gpr[EXEC_BX] = UINT64_MAX;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 64u);

        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, popcnt32, sizeof popcnt32);
        g_cpu.gpr[EXEC_AX] = 0x1234567800000000ULL;
        g_cpu.gpr[EXEC_BX] = 0x00000007ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000000000003ULL);
    }

    /* TZCNT eax, ebx (F3 0F BC C3) and LZCNT eax, ebx (F3 0F BD C3). */
    {
        static const uint8_t tzcnt32[] = {0xF3, 0x0F, 0xBC, 0xC3};
        static const uint8_t lzcnt32[] = {0xF3, 0x0F, 0xBD, 0xC3};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, tzcnt32, sizeof tzcnt32);
        g_cpu.gpr[EXEC_BX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 32u);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);

        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, tzcnt32, sizeof tzcnt32);
        g_cpu.gpr[EXEC_BX] = 0x11u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0u);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);

        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lzcnt32, sizeof lzcnt32);
        g_cpu.gpr[EXEC_BX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 32u);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);

        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lzcnt32, sizeof lzcnt32);
        g_cpu.gpr[EXEC_BX] = 0x00100000u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 11u);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
        CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);
    }

    /* Prefix rejections: missing F3 on B8, F2 prefix on B8/BC/BD, F3 0F 90, LOCK. */
    {
        static const uint8_t no_f3[] = {0x0F, 0xB8, 0xC3};
        static const uint8_t f2_b8[] = {0xF2, 0x0F, 0xB8, 0xC3};
        static const uint8_t f3_90[] = {0xF3, 0x0F, 0x90};
        static const uint8_t lock_popcnt[] = {0xF0, 0xF3, 0x0F, 0xB8, 0xC3};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, no_f3, sizeof no_f3);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, f2_b8, sizeof f2_b8);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, f3_90, sizeof f3_90);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_popcnt, sizeof lock_popcnt);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    }

    /* BSF (0F BC) / BSR (0F BD) without F3 still behave as before. */
    {
        static const uint8_t bsf_bsr[] = {0x0F, 0xBC, 0xC3, 0x0F, 0xBD, 0xC3};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bsf_bsr, sizeof bsf_bsr);
        g_cpu.gpr[EXEC_BX] = 0x00100020u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 5u);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 20u);
    }
}

static void phase10_movbe(void) {
    /* 16/32/64-bit MOVBE load and store. */
    {
        static const uint8_t movbe32[] = {0x0F, 0x38, 0xF0, 0x03, 0x0F, 0x38, 0xF1, 0x0B};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movbe32, sizeof movbe32);
        g_cpu.gpr[EXEC_BX] = 0x600;
        g_cpu.flags = 0x202u | EXEC_F_CF | EXEC_F_ZF;
        g_mem[0x600] = 0x12;
        g_mem[0x601] = 0x34;
        g_mem[0x602] = 0x56;
        g_mem[0x603] = 0x78;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678u);
        CHECK_I64(g_cpu.flags, 0x202u | EXEC_F_CF | EXEC_F_ZF);

        g_cpu.gpr[EXEC_CX] = 0xAABBCCDDu;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x600], 0xAAu);
        CHECK_I64(g_mem[0x601], 0xBBu);
        CHECK_I64(g_mem[0x602], 0xCCu);
        CHECK_I64(g_mem[0x603], 0xDDu);
    }
    {
        static const uint8_t movbe64[] = {0x48, 0x0F, 0x38, 0xF0, 0x03};
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, movbe64, sizeof movbe64);
        g_cpu.gpr[EXEC_BX] = 0x610;
        const uint8_t be[8] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
        memcpy(g_mem + 0x610, be, 8);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x0123456789ABCDEFULL);
    }
    /* Rejections: mod==3, F2 (CRC32), unsupported op3, truncated op3, LOCK. */
    {
        static const uint8_t mod3[] = {0x0F, 0x38, 0xF0, 0xC3};
        static const uint8_t f2_bad[] = {0xF2, 0x0F, 0x38, 0x00, 0x03};
        static const uint8_t bad_op3[] = {0x0F, 0x38, 0x00, 0xC0};
        static const uint8_t trunc[] = {0x0F, 0x38};
        static const uint8_t lock_mb[] = {0xF0, 0x0F, 0x38, 0xF0, 0x03};
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mod3, sizeof mod3);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, f2_bad, sizeof f2_bad);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_op3, sizeof bad_op3);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, trunc, sizeof trunc);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_mb, sizeof lock_mb);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    }
}

static void phase10_profile_gating(void) {
    static const uint8_t lfence[] = {0x0F, 0xAE, 0xE8};
    static const uint8_t stmxcsr[] = {0x0F, 0xAE, 0x1B};
    static const uint8_t popcnt[] = {0xF3, 0x0F, 0xB8, 0xC3};
    static const uint8_t tzcnt[] = {0xF3, 0x0F, 0xBC, 0xC3};
    static const uint8_t lzcnt[] = {0xF3, 0x0F, 0xBD, 0xC3};
    static const uint8_t movbe[] = {0x0F, 0x38, 0xF0, 0x03};

    /* pentium lacks SSE/SSE2. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, stmxcsr, sizeof stmxcsr);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("pentium");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lfence, sizeof lfence);
    g_cpu.profile = cpu_lookup("pentium");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* pentium3 has SSE but lacks SSE2. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, stmxcsr, sizeof stmxcsr);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lfence, sizeof lfence);
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* core2 lacks POPCNT/BMI1/ABM/MOVBE. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, popcnt, sizeof popcnt);
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, tzcnt, sizeof tzcnt);
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lzcnt, sizeof lzcnt);
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movbe, sizeof movbe);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* icelake has all Phase 10 features. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lfence, sizeof lfence);
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, popcnt, sizeof popcnt);
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, tzcnt, sizeof tzcnt);
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lzcnt, sizeof lzcnt);
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movbe, sizeof movbe);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
}

static void phase11_cache_hints(void) {
    static const uint8_t clflushopt[] = {0x66, 0x0F, 0xAE, 0x3B}; /* clflushopt [ebx] */
    static const uint8_t clwb[] = {0x66, 0x0F, 0xAE, 0x33};       /* clwb [ebx] */
    static const uint8_t clwb_no66[] = {0x0F, 0xAE, 0x33};        /* 0F AE /6 without 66 */
    static const uint8_t clwb_reg[] = {0x66, 0x0F, 0xAE, 0xF1};   /* mod=3, rm!=0 invalid */
    static const uint8_t lock_clwb[] = {0xF0, 0x66, 0x0F, 0xAE, 0x33};
    uint64_t f0;

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clflushopt, sizeof clflushopt);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.flags = 0x0CD5u;
    f0 = g_cpu.flags;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x104);
    CHECK(g_cpu.cycle_count == 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clwb, sizeof clwb);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.flags = 0x0CD5u;
    f0 = g_cpu.flags;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x104);
    CHECK(g_cpu.cycle_count == 1);

    /* Out-of-range memory operand returns EXEC_ERR_MEM_RANGE. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clflushopt, sizeof clflushopt);
    g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clwb, sizeof clwb);
    g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);

    /* Negative cases: missing 66 on /6, mod=3, LOCK. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clwb_no66, sizeof clwb_no66);
    g_cpu.gpr[EXEC_BX] = 0x500;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clwb_reg, sizeof clwb_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_clwb, sizeof lock_clwb);
    g_cpu.gpr[EXEC_BX] = 0x500;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase11_crc32(void) {
    /* RFC 3720 / iSCSI CRC-32C of "123456789" (with ~0 init and ~ final) = 0xE3069283.
     * So raw instruction starting from 0xFFFFFFFF produces ~0xE3069283 = 0x1CF96D7Cu. */
    static const uint8_t digits[] = "123456789";
    static const uint8_t crc_r32_m8[] = {0xF2, 0x0F, 0x38, 0xF0, 0x03}; /* crc32 eax, [ebx] */
    static const uint8_t crc_r32_r8[] = {0xF2, 0x0F, 0x38, 0xF0, 0xC3}; /* crc32 eax, bl */
    static const uint8_t crc_r32_m16[] = {0x66, 0xF2, 0x0F,
                                          0x38, 0xF1, 0x03};             /* crc32 eax, word [ebx] */
    static const uint8_t crc_r32_r32[] = {0xF2, 0x0F, 0x38, 0xF1, 0xC3}; /* crc32 eax, ebx */
    static const uint8_t crc_r64_r64[] = {0xF2, 0x48, 0x0F, 0x38, 0xF1, 0xC3}; /* crc32 rax, rbx */
    static const uint8_t crc_r64_m8[] = {0xF2, 0x48, 0x0F,
                                         0x38, 0xF0, 0x03}; /* crc32 rax, byte [ebx] */
    static const uint8_t crc_r32_m8_64[] = {0xF2, 0x0F, 0x38, 0xF0,
                                            0x03}; /* 32-bit dest keeps upper 32 */
    static const uint8_t crc_bad_66_f0[] = {0x66, 0xF2, 0x0F, 0x38, 0xF0, 0xC3};
    static const uint8_t crc_bad_66_w[] = {0x66, 0xF2, 0x48, 0x0F, 0x38, 0xF1, 0xC3};
    static const uint8_t crc_16[] = {0xF2, 0x0F, 0x38, 0xF0, 0xC3};
    static const uint8_t lock_crc[] = {0xF0, 0xF2, 0x0F, 0x38, 0xF0, 0x03};
    static const uint8_t bad_f2_0f[] = {0xF2, 0x0F, 0xB8, 0xC3};
    uint64_t f0;
    uint32_t eax_expected;

    /* Feed "123456789" byte-by-byte via memory operand. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_m8, sizeof crc_r32_m8);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    g_cpu.flags = 0x0843u;
    f0 = g_cpu.flags;
    for (size_t i = 0; i < 9; i++) {
        g_mem[0x600 + i] = digits[i];
        g_cpu.gpr[EXEC_BX] = 0x600 + i;
        g_cpu.ip = 0x100;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.flags == f0);
    }
    CHECK((~((uint32_t)g_cpu.gpr[EXEC_AX])) == 0xE3069283u);

    /* Register byte source crc32 eax, bl. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_r8, sizeof crc_r32_r8);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    for (size_t i = 0; i < 9; i++) {
        g_cpu.gpr[EXEC_BX] = digits[i];
        g_cpu.ip = 0x100;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK((~((uint32_t)g_cpu.gpr[EXEC_AX])) == 0xE3069283u);

    /* 16-bit memory source matches two consecutive bytes. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_m16, sizeof crc_r32_m16);
    g_mem[0x600] = '1';
    g_mem[0x601] = '2';
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    g_cpu.gpr[EXEC_BX] = 0x600;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    eax_expected = (uint32_t)g_cpu.gpr[EXEC_AX];
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_r8, sizeof crc_r32_r8);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    g_cpu.gpr[EXEC_BX] = '1';
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    g_cpu.ip = 0x100;
    g_cpu.gpr[EXEC_BX] = '2';
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((uint32_t)g_cpu.gpr[EXEC_AX] == eax_expected);

    /* 32-bit register source matches four bytes LSB-first. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_r32, sizeof crc_r32_r32);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    g_cpu.gpr[EXEC_BX] = 0x34333231u; /* "1234" */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    eax_expected = (uint32_t)g_cpu.gpr[EXEC_AX];
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_r8, sizeof crc_r32_r8);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    for (int i = 0; i < 4; i++) {
        g_cpu.gpr[EXEC_BX] = (uint64_t)('1' + i);
        g_cpu.ip = 0x100;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
    }
    CHECK((uint32_t)g_cpu.gpr[EXEC_AX] == eax_expected);

    /* 64-bit crc32 rax, rbx zero-extends 32-bit result into rax. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, crc_r64_r64, sizeof crc_r64_r64);
    g_cpu.gpr[EXEC_AX] = 0xDEAD0000FFFFFFFFull;
    g_cpu.gpr[EXEC_BX] = 0x3837363534333231ull; /* "12345678" */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.gpr[EXEC_AX] >> 32) == 0);
    eax_expected = (uint32_t)g_cpu.gpr[EXEC_AX];
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, crc_r64_m8, sizeof crc_r64_m8);
    g_cpu.gpr[EXEC_AX] = eax_expected;
    g_mem[0x600] = '9';
    g_cpu.gpr[EXEC_BX] = 0x600;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((~g_cpu.gpr[EXEC_AX] & 0xFFFFFFFFull) == 0xE3069283ull);
    CHECK((g_cpu.gpr[EXEC_AX] >> 32) == 0);

    /* 32-bit dest in 64-bit mode zero-extends upper 32 bits (ADR-0300). */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, crc_r32_m8_64, sizeof crc_r32_m8_64);
    g_cpu.gpr[EXEC_AX] = 0xABCD1234FFFFFFFFull;
    g_mem[0x600] = '1';
    g_cpu.gpr[EXEC_BX] = 0x600;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.gpr[EXEC_AX] >> 32) == 0u);

    /* Negative cases. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc_bad_66_f0, sizeof crc_bad_66_f0);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, crc_bad_66_w, sizeof crc_bad_66_w);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, crc_16, sizeof crc_16);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_crc, sizeof lock_crc);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_f2_0f, sizeof bad_f2_0f);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase11_adx(void) {
    static const uint8_t adcx32[] = {0x66, 0x0F, 0x38, 0xF6, 0xC3};       /* adcx eax, ebx */
    static const uint8_t adox32[] = {0xF3, 0x0F, 0x38, 0xF6, 0xC3};       /* adox eax, ebx */
    static const uint8_t adcx64[] = {0x66, 0x48, 0x0F, 0x38, 0xF6, 0xC3}; /* adcx rax, rbx */
    static const uint8_t adox64[] = {0xF3, 0x48, 0x0F, 0x38, 0xF6, 0xC3}; /* adox rax, rbx */
    static const uint8_t adcx_m32[] = {0x66, 0x0F, 0x38, 0xF6, 0x03};     /* adcx eax, [ebx] */
    static const uint8_t adx_none[] = {0x0F, 0x38, 0xF6, 0xC3};
    static const uint8_t adx_both[] = {0x66, 0xF3, 0x0F, 0x38, 0xF6, 0xC3};
    static const uint8_t adx_f2[] = {0xF2, 0x0F, 0x38, 0xF6, 0xC3};
    static const uint8_t adx_16[] = {0xF3, 0x0F, 0x38, 0xF6, 0xC3};
    static const uint8_t lock_adcx[] = {0xF0, 0x66, 0x0F, 0x38, 0xF6, 0x03};
    uint64_t f0;

    /* 32-bit ADCX: updates CF only, leaves OF/SF/ZF/AF/PF untouched. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adcx32, sizeof adcx32);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    g_cpu.gpr[EXEC_BX] = 0;
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_OF) | (1u << EXEC_F_ZF) | (1u << EXEC_F_AF);
    f0 = g_cpu.flags;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0);
    CHECK(g_cpu.flags == f0); /* CF stayed 1, OF/ZF/AF unchanged */

    /* 32-bit ADCX carry clears when no overflow. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adcx32, sizeof adcx32);
    g_cpu.gpr[EXEC_AX] = 10;
    g_cpu.gpr[EXEC_BX] = 5;
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_OF) | (1u << EXEC_F_SF) | (1u << EXEC_F_PF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 16);
    CHECK(g_cpu.flags == ((1u << EXEC_F_OF) | (1u << EXEC_F_SF) | (1u << EXEC_F_PF)));

    /* 32-bit ADOX: updates OF only, leaves CF/SF/ZF/AF/PF untouched. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adox32, sizeof adox32);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFu;
    g_cpu.gpr[EXEC_BX] = 1;
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_OF) | (1u << EXEC_F_ZF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 1);
    CHECK(g_cpu.flags == ((1u << EXEC_F_CF) | (1u << EXEC_F_OF) | (1u << EXEC_F_ZF)));

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adox32, sizeof adox32);
    g_cpu.gpr[EXEC_AX] = 3;
    g_cpu.gpr[EXEC_BX] = 4;
    g_cpu.flags = (1u << EXEC_F_OF) | (1u << EXEC_F_CF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 8);
    CHECK(g_cpu.flags == (1u << EXEC_F_CF)); /* OF cleared, CF unchanged */

    /* 64-bit ADCX and ADOX carry-out. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, adcx64, sizeof adcx64);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFull;
    g_cpu.gpr[EXEC_BX] = 0;
    g_cpu.flags = (1u << EXEC_F_CF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 0);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, adox64, sizeof adox64);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFFFFFFFFFull;
    g_cpu.gpr[EXEC_BX] = 0;
    g_cpu.flags = (1u << EXEC_F_OF) | (1u << EXEC_F_CF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    /* Memory operand. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adcx_m32, sizeof adcx_m32);
    g_cpu.gpr[EXEC_AX] = 20;
    g_cpu.gpr[EXEC_BX] = 0x600;
    g_mem[0x600] = 0x22;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x36);

    /* Negative prefix combinations. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adx_none, sizeof adx_none);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adx_both, sizeof adx_both);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adx_f2, sizeof adx_f2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, adx_16, sizeof adx_16);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_adcx, sizeof lock_adcx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase11_profile_gating(void) {
    static const uint8_t clflushopt[] = {0x66, 0x0F, 0xAE, 0x3B};
    static const uint8_t clwb[] = {0x66, 0x0F, 0xAE, 0x33};
    static const uint8_t crc32[] = {0xF2, 0x0F, 0x38, 0xF0, 0xC3};
    static const uint8_t adcx[] = {0x66, 0x0F, 0x38, 0xF6, 0xC3};
    static const uint8_t adox[] = {0xF3, 0x0F, 0x38, 0xF6, 0xC3};

    /* pentium3 has SSE but lacks SSE2. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clflushopt, sizeof clflushopt);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clwb, sizeof clwb);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* core2 lacks SSE4.2 and ADX. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc32, sizeof crc32);
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adcx, sizeof adcx);
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* nehalem has SSE4.2 but lacks ADX. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, crc32, sizeof crc32);
    g_cpu.profile = cpu_lookup("nehalem");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adcx, sizeof adcx);
    g_cpu.profile = cpu_lookup("nehalem");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adox, sizeof adox);
    g_cpu.profile = cpu_lookup("nehalem");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* broadwell has all Phase 11 features. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clflushopt, sizeof clflushopt);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, clwb, sizeof clwb);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adcx, sizeof adcx);
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, adox, sizeof adox);
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
}

static void phase12_hints(void) {
    static const uint8_t endbr64[] = {0xF3, 0x0F, 0x1E, 0xFA};
    static const uint8_t endbr32[] = {0xF3, 0x0F, 0x1E, 0xFB};
    static const uint8_t serialize[] = {0x0F, 0x01, 0xE8};
    static const uint8_t endbr64_nof3[] = {0x0F, 0x1E, 0xFA};
    static const uint8_t endbr_bad[] = {0xF3, 0x0F, 0x1E, 0xFC};
    static const uint8_t lock_endbr64[] = {0xF0, 0xF3, 0x0F, 0x1E, 0xFA};
    static const uint8_t lock_serialize[] = {0xF0, 0x0F, 0x01, 0xE8};
    uint16_t f0 = 0x0CD5u;

    /* ENDBR64 / ENDBR32 / SERIALIZE are deterministic no-ops. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.flags = f0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x104);
    CHECK(g_cpu.cycle_count == 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, endbr32, sizeof endbr32);
    g_cpu.flags = f0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x104);
    CHECK(g_cpu.cycle_count == 1);

    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.flags = f0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x104);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, serialize, sizeof serialize);
    g_cpu.flags = f0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x103);
    CHECK(g_cpu.cycle_count == 1);

    /* Negative cases: missing F3, invalid sub-opcode, LOCK prefix. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64_nof3, sizeof endbr64_nof3);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr_bad, sizeof endbr_bad);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lock_endbr64, sizeof lock_endbr64);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lock_serialize, sizeof lock_serialize);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase12_rdpid(void) {
    static const uint8_t rdpid_eax[] = {0xF3, 0x0F, 0xC7, 0xF8};       /* rdpid eax/rax */
    static const uint8_t rdpid_r12[] = {0xF3, 0x41, 0x0F, 0xC7, 0xFC}; /* rdpid r12 */
    static const uint8_t rdpid_mem[] = {0xF3, 0x0F, 0xC7, 0x3B};       /* mod!=3 */
    static const uint8_t f3_cx8[] = {0xF3, 0x0F, 0xC7, 0x0B};          /* F3 0F C7 /1 */
    static const uint8_t f3_rdrand[] = {0xF3, 0x0F, 0xC7, 0xF0};       /* F3 0F C7 /6 */
    static const uint8_t lock_rdpid[] = {0xF0, 0xF3, 0x0F, 0xC7, 0xF8};
    uint16_t f0 = 0x0CD5u;

    /* 32-bit mode clears low 32 bits of EAX (reg_set(..., 4, 0) keeps upper 32 bits). */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, rdpid_eax, sizeof rdpid_eax);
    g_cpu.gpr[EXEC_AX] = 0x123456789ABCDEF0ULL;
    g_cpu.flags = f0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1234567800000000ULL);
    CHECK(g_cpu.flags == f0);
    CHECK(g_cpu.ip == 0x104);

    /* 64-bit mode writes 0 to full 64-bit RAX and R12. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdpid_eax, sizeof rdpid_eax);
    g_cpu.gpr[EXEC_AX] = 0xDEADBEEFCAFEBABEULL;
    g_cpu.flags = f0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0ULL);
    CHECK(g_cpu.flags == f0);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdpid_r12, sizeof rdpid_r12);
    g_cpu.gpr[12] = 0x0123456789ABCDEFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[12] == 0ULL);

    /* Negative cases: 16-bit mode, memory operand, /1, /6, LOCK. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, rdpid_eax, sizeof rdpid_eax);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdpid_mem, sizeof rdpid_mem);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f3_cx8, sizeof f3_cx8);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f3_rdrand, sizeof f3_rdrand);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lock_rdpid, sizeof lock_rdpid);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase12_prefetch(void) {
    static const uint8_t p_nta[] = {0x0F, 0x18, 0x03}; /* prefetchnta [ebx] */
    static const uint8_t p_t0[] = {0x0F, 0x18, 0x0B};  /* prefetcht0 [ebx] */
    static const uint8_t p_t1[] = {0x0F, 0x18, 0x13};  /* prefetcht1 [ebx] */
    static const uint8_t p_t2[] = {0x0F, 0x18, 0x1B};  /* prefetcht2 [ebx] */
    static const uint8_t p_w[] = {0x0F, 0x0D, 0x0B};   /* prefetchw [ebx] */
    static const uint8_t p_wt1[] = {0x0F, 0x0D, 0x13}; /* prefetchwt1 [ebx] */
    static const uint8_t p_reg[] = {0x0F, 0x18, 0xC0}; /* mod=3 invalid */
    static const uint8_t p_bad[] = {0x0F, 0x18, 0x23}; /* /4 invalid */
    static const uint8_t pw_bad[] = {0x0F, 0x0D,
                                     0x1B}; /* /3 invalid (/0 is PREFETCH per ADR-0295) */
    static const uint8_t lock_pw[] = {0xF0, 0x0F, 0x0D, 0x0B};
    const uint8_t *cases[] = {p_nta, p_t0, p_t1, p_t2, p_w, p_wt1};
    uint16_t f0 = 0x0CD5u;
    size_t i;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, cases[i], 3);
        g_cpu.gpr[EXEC_BX] = 0x500;
        g_cpu.flags = f0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.flags == f0);
        CHECK(g_cpu.ip == 0x103);
        CHECK(g_cpu.cycle_count == 1);

        setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, cases[i], 3);
        g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    }

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, p_reg, sizeof p_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, p_bad, sizeof p_bad);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, pw_bad, sizeof pw_bad);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_pw, sizeof lock_pw);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase12_profile_gating(void) {
    static const uint8_t endbr64[] = {0xF3, 0x0F, 0x1E, 0xFA};
    static const uint8_t serialize[] = {0x0F, 0x01, 0xE8};
    static const uint8_t rdpid[] = {0xF3, 0x0F, 0xC7, 0xF8};
    static const uint8_t p_t0[] = {0x0F, 0x18, 0x0B};
    static const uint8_t p_w[] = {0x0F, 0x0D, 0x0B};
    static const uint8_t p_wt1[] = {0x0F, 0x0D, 0x13};

    /* broadwell lacks cet, serialize, rdpid, prefetchwt1; has sse and prefetchw. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, serialize, sizeof serialize);
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdpid, sizeof rdpid);
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, p_wt1, sizeof p_wt1);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, p_w, sizeof p_w);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* knl has prefetchwt1, prefetchw, and sse. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, p_wt1, sizeof p_wt1);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("knl");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* TC-501: knl has RDSEED in its audited row; haswell lacks rdseed. */
    {
        static const uint8_t rdseed_rax[] = {0x48, 0x0F, 0xC7, 0xF8};
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdseed_rax, sizeof rdseed_rax);
        g_cpu.profile = cpu_lookup("knl");
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdseed_rax, sizeof rdseed_rax);
        g_cpu.profile = cpu_lookup("haswell");
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    }

    /* k5 lacks SSE; pentium3 has SSE but lacks prefetchw. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, p_t0, sizeof p_t0);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("k5");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, p_t0, sizeof p_t0);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, p_w, sizeof p_w);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* Named modern profiles (TC-491): icelake/zen2 have rdpid only;
       tigerlake/zen3/zen4 add cet; alderlake adds serialize. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdpid, sizeof rdpid);
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.profile = cpu_lookup("icelake");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.profile = cpu_lookup("tigerlake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, serialize, sizeof serialize);
    g_cpu.profile = cpu_lookup("tigerlake");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, serialize, sizeof serialize);
    g_cpu.profile = cpu_lookup("alderlake");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdpid, sizeof rdpid);
    g_cpu.profile = cpu_lookup("zen2");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.profile = cpu_lookup("zen2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, endbr64, sizeof endbr64);
    g_cpu.profile = cpu_lookup("zen3");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, serialize, sizeof serialize);
    g_cpu.profile = cpu_lookup("zen4");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
}

/* ---------------- TC-492 / ADR-0295 Phase 13 ---------------- */

static void phase13_multibyte_nop(void) {
    /* 0F 1F 00 (nop dword [eax]) and unmapped base: no bounds check! */
    static const uint8_t nop3[] = {0x0F, 0x1F, 0x00};
    static const uint8_t nop4[] = {0x0F, 0x1F, 0x40, 0x00};
    static const uint8_t nop8[] = {0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00};
    static const uint8_t nop6_66[] = {0x66, 0x0F, 0x1F, 0x44, 0x00, 0x00};
    static const uint8_t nop_reg[] = {0x0F, 0x1F, 0xC0};
    static const uint8_t nop_bad_reg[] = {0x0F, 0x1F, 0x08};     /* /1 */
    static const uint8_t nop_rex_r[] = {0x44, 0x0F, 0x1F, 0x00}; /* /8 */
    static const uint8_t nop_lock[] = {0xF0, 0x0F, 0x1F, 0x00};
    static const uint8_t nop_trunc1[] = {0x0F, 0x1F};
    static const uint8_t nop_trunc2[] = {0x0F, 0x1F, 0x84, 0x00};
    static const uint8_t nop_f3[] = {0xF3, 0x0F, 0x1F, 0x00};

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, nop3, sizeof nop3);
    g_cpu.gpr[EXEC_AX] = 0xDEADBEEFULL; /* deliberately out of range */
    g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_ZF));
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x103);
    CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_ZF));
    CHECK_I64(exec_cycle_count(&g_cpu), 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, nop4, sizeof nop4);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x104);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop8, sizeof nop8);
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFF00000000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x108);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop6_66, sizeof nop6_66);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x106);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_reg, sizeof nop_reg);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x103);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_bad_reg, sizeof nop_bad_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_rex_r, sizeof nop_rex_r);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_lock, sizeof nop_lock);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_f3, sizeof nop_f3);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_trunc1, sizeof nop_trunc1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, nop_trunc2, sizeof nop_trunc2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
}

static void phase13_cldemote_prefetch(void) {
    static const uint8_t cldemote[] = {0x0F, 0x1C, 0x03}; /* cldemote [rbx] */
    static const uint8_t cldemote_reg[] = {0x0F, 0x1C, 0xC0};
    static const uint8_t cldemote_bad_reg[] = {0x0F, 0x1C, 0x0B};     /* /1 */
    static const uint8_t cldemote_rex_r[] = {0x44, 0x0F, 0x1C, 0x03}; /* /8 */
    static const uint8_t cldemote_lock[] = {0xF0, 0x0F, 0x1C, 0x03};
    static const uint8_t cldemote_trunc[] = {0x0F, 0x1C};
    static const uint8_t prefetch[] = {0x0F, 0x0D, 0x03}; /* prefetch [rbx] */
    static const uint8_t prefetch_reg[] = {0x0F, 0x0D, 0xC0};
    static const uint8_t prefetch_lock[] = {0xF0, 0x0F, 0x0D, 0x03};

    /* CLDEMOTE valid flat 64-bit */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote, sizeof cldemote);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.flags = fl(EXEC_F_OF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x103);
    CHECK_I64(g_cpu.flags, fl(EXEC_F_OF));
    CHECK_I64(exec_cycle_count(&g_cpu), 1);

    /* CLDEMOTE out-of-range flat */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote, sizeof cldemote);
    g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);

    /* CLDEMOTE segmented 16-bit in-range and out-of-range (0F 1C 07 = [BX]). */
    {
        static const uint8_t cldemote16[] = {0x0F, 0x1C, 0x07};
        setup_seg(0x100, cldemote16, sizeof cldemote16, 1);
        g_cpu.gpr[EXEC_BX] = 0x100;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x103);

        setup_seg_small(0x100, cldemote16, sizeof cldemote16);
        g_cpu.seg[1] = 0xFFFF; /* DS */
        g_cpu.gpr[EXEC_BX] = 0xFFFF;
        g_cpu.a20_enabled = 1;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    }

    /* CLDEMOTE negative forms */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote_reg, sizeof cldemote_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote_bad_reg, sizeof cldemote_bad_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote_rex_r, sizeof cldemote_rex_r);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote_lock, sizeof cldemote_lock);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote_trunc, sizeof cldemote_trunc);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);

    /* 3DNow! PREFETCH (0F 0D /0) valid, bounds check, and negative forms */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, prefetch, sizeof prefetch);
    g_cpu.gpr[EXEC_BX] = 0x500;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x103);
    CHECK_I64(exec_cycle_count(&g_cpu), 1);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, prefetch, sizeof prefetch);
    g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, prefetch_reg, sizeof prefetch_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, prefetch_lock, sizeof prefetch_lock);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase13_wait(void) {
    static const uint8_t wait_op[] = {0x9B};
    static const uint8_t wait_lock[] = {0xF0, 0x9B};
    static const uint8_t wait_f2[] = {0xF2, 0x9B};
    static const uint8_t wait_f3[] = {0xF3, 0x9B};

    for (int i = 0; i < 3; i++) {
        int bits = i == 0 ? 16 : (i == 1 ? 32 : 64);
        setup_flat_mem(bits, 0x100, g_mem, EXEC_MEM_SIZE, wait_op, sizeof wait_op);
        g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_SF));
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.ip, 0x101);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_SF));
        CHECK_I64(exec_cycle_count(&g_cpu), 1);
    }

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, wait_lock, sizeof wait_lock);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, wait_f2, sizeof wait_f2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, wait_f3, sizeof wait_f3);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase13_profile_gating(void) {
    static const uint8_t nop3[] = {0x0F, 0x1F, 0x00};
    static const uint8_t cldemote[] = {0x0F, 0x1C, 0x03};
    static const uint8_t prefetch[] = {0x0F, 0x0D, 0x03};
    static const uint8_t wait_op[] = {0x9B};

    /* k5 lacks i686; pentium3 has i686. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, nop3, sizeof nop3);
    g_cpu.profile = cpu_lookup("k5");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, nop3, sizeof nop3);
    g_cpu.profile = cpu_lookup("pentium3");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* WAIT is baseline i8086+: allowed on k5. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, wait_op, sizeof wait_op);
    g_cpu.profile = cpu_lookup("k5");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* broadwell lacks cldemote and amd3dnow; profile == NULL enables both. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote, sizeof cldemote);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* sapphirerapids lists cldemote (Intel SDM: Sapphire Rapids). */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote, sizeof cldemote);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("sapphirerapids");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, prefetch, sizeof prefetch);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = cpu_lookup("broadwell");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cldemote, sizeof cldemote);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = NULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, prefetch, sizeof prefetch);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_cpu.profile = NULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
}

/* ================================================================
 * Phase 14: VEX3 GPR prefix decoder + BMI1 (TC-493 / ADR-0296)
 * ================================================================ */

static void phase14_vex3_bmi1_32(void) {
    /* VEX3(R=1,X=1,B=1,mm=2 -> b1=0xE2; W=0,vvvv,L=0,pp=0 -> b2=(~vvvv<<3)&0x78) */
    /* ANDN eax, ecx, edx:  C4 E2 70 F2 C2  (vvvv=1=ECX, reg=0=EAX, rm=2=EDX) */
    static const uint8_t andn_rr[] = {0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    /* ANDN eax, ecx, [ebx]: C4 E2 70 F2 03 */
    static const uint8_t andn_rm[] = {0xC4, 0xE2, 0x70, 0xF2, 0x03};
    /* BEXTR eax, edx, ecx: C4 E2 70 F7 C2  (reg=0=EAX, rm=2=EDX, vvvv=1=ECX) */
    static const uint8_t bextr_rr[] = {0xC4, 0xE2, 0x70, 0xF7, 0xC2};
    /* BEXTR eax, [ebx], ecx: C4 E2 70 F7 03 */
    static const uint8_t bextr_rm[] = {0xC4, 0xE2, 0x70, 0xF7, 0x03};
    /* BLSR ecx, edx:   C4 E2 70 F3 CA (reg=1, vvvv=1=ECX, rm=2=EDX) */
    static const uint8_t blsr_rr[] = {0xC4, 0xE2, 0x70, 0xF3, 0xCA};
    /* BLSMSK ecx, edx: C4 E2 70 F3 D2 (reg=2, vvvv=1=ECX, rm=2=EDX) */
    static const uint8_t blsmsk_rr[] = {0xC4, 0xE2, 0x70, 0xF3, 0xD2};
    /* BLSI ecx, edx:   C4 E2 70 F3 DA (reg=3, vvvv=1=ECX, rm=2=EDX) */
    static const uint8_t blsi_rr[] = {0xC4, 0xE2, 0x70, 0xF3, 0xDA};
    /* BLSI ecx, [ebx]: C4 E2 70 F3 1B (reg=3, vvvv=1=ECX, rm=[ebx]) */
    static const uint8_t blsi_rm[] = {0xC4, 0xE2, 0x70, 0xF3, 0x1B};

    /* ANDN reg-reg: ~0x0F0F0F0F & 0xFFFF00FF = 0xF0F000F0, SF=1, ZF=0, CF=0, OF=0, AF/PF kept. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, andn_rr, sizeof andn_rr);
    g_cpu.gpr[EXEC_CX] = 0x0F0F0F0FULL;
    g_cpu.gpr[EXEC_DX] = 0xFFFF00FFULL;
    g_cpu.flags =
        (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_PF) | fl(EXEC_F_ZF));
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.ip, 0x105);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0xF0F000F0ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_OF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_AF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_PF), 1);

    /* ANDN memory operand yielding zero -> ZF=1, SF=0. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, andn_rm, sizeof andn_rm);
    g_cpu.gpr[EXEC_CX] = 0xFFFFFFFFULL;
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_mem[0x500] = 0x78;
    g_mem[0x501] = 0x56;
    g_mem[0x502] = 0x34;
    g_mem[0x503] = 0x12;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 0);

    /* BEXTR normal: src=0x12345678, start=8, len=16 -> 0x3456; AF/SF/PF kept. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bextr_rr, sizeof bextr_rr);
    g_cpu.gpr[EXEC_DX] = 0x12345678ULL;
    g_cpu.gpr[EXEC_CX] = 0x1008ULL;
    g_cpu.flags =
        (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_SF) | fl(EXEC_F_PF));
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x3456ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_OF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_AF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_PF), 1);

    /* BEXTR edge cases: len=0 -> 0; start>=32 -> 0; len>=avail -> shift only. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bextr_rr, sizeof bextr_rr);
    g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFULL;
    g_cpu.gpr[EXEC_CX] = 0x0000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bextr_rr, sizeof bextr_rr);
    g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFULL;
    g_cpu.gpr[EXEC_CX] = 0x0820ULL; /* start=32 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bextr_rm, sizeof bextr_rm);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_mem[0x500] = 0x78;
    g_mem[0x501] = 0x56;
    g_mem[0x502] = 0x34;
    g_mem[0x503] = 0x12;
    g_cpu.gpr[EXEC_CX] = 0xFF18ULL; /* start=24, len=255 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12ULL);

    /* BLSR: 0x14 -> 0x10, CF=0, ZF=0, SF=0, OF=0; 0 -> 0, CF=1, ZF=1. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsr_rr, sizeof blsr_rr);
    g_cpu.gpr[EXEC_DX] = 0x14ULL;
    g_cpu.flags = (uint16_t)(fl(EXEC_F_CF) | fl(EXEC_F_OF) | fl(EXEC_F_AF) | fl(EXEC_F_PF));
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0x10ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_OF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_AF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_PF), 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsr_rr, sizeof blsr_rr);
    g_cpu.gpr[EXEC_DX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);

    /* BLSMSK: 0x14 -> 0x07, CF=0, ZF=0; 0 -> 0xFFFFFFFF, CF=1, ZF=0, SF=1. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsmsk_rr, sizeof blsmsk_rr);
    g_cpu.gpr[EXEC_DX] = 0x14ULL;
    g_cpu.flags = fl(EXEC_F_ZF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0x07ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsmsk_rr, sizeof blsmsk_rr);
    g_cpu.gpr[EXEC_DX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0xFFFFFFFFULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);

    /* BLSI: 0x14 -> 0x04, CF=1, ZF=0; 0 -> 0, CF=0, ZF=1; mem [ebx]. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsi_rr, sizeof blsi_rr);
    g_cpu.gpr[EXEC_DX] = 0x14ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0x04ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 0);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsi_rr, sizeof blsi_rr);
    g_cpu.gpr[EXEC_DX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 0);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_ZF), 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, blsi_rm, sizeof blsi_rm);
    g_cpu.gpr[EXEC_BX] = 0x500;
    g_mem[0x500] = 0x00;
    g_mem[0x501] = 0x00;
    g_mem[0x502] = 0x00;
    g_mem[0x503] = 0x80;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[EXEC_CX], 0x80000000ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 1);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);
}

static void phase14_vex3_bmi1_64(void) {
    /* ANDN r8, r9, r10: R=0,X=1,B=0,mm=2 -> b1=0x42; W=1,vvvv=9(~9=6 -> 0x30) -> b2=0xB0 */
    static const uint8_t andn_r8_r9_r10[] = {0xC4, 0x42, 0xB0, 0xF2, 0xC2};
    /* BEXTR r10, r8, r9: R=0,X=1,B=0,mm=2 -> b1=0x42; W=1,vvvv=9(0x30) -> b2=0xB0; reg=2,rm=0 */
    static const uint8_t bextr_r10_r8_r9[] = {0xC4, 0x42, 0xB0, 0xF7, 0xD0};
    /* BLSI r9, r10: R=1,X=1,B=0,mm=2 -> b1=0xC2; W=1,vvvv=9(0x30) -> b2=0xB0; reg=3,rm=2 */
    static const uint8_t blsi_r9_r10[] = {0xC4, 0xC2, 0xB0, 0xF3, 0xDA};
    /* BLSMSK r9, r10: reg=2 */
    static const uint8_t blsmsk_r9_r10[] = {0xC4, 0xC2, 0xB0, 0xF3, 0xD2};
    /* BLSR r9, r10: reg=1 */
    static const uint8_t blsr_r9_r10[] = {0xC4, 0xC2, 0xB0, 0xF3, 0xCA};

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, andn_r8_r9_r10, sizeof andn_r8_r9_r10);
    g_cpu.gpr[9] = 0x0F0F0F0F0000FFFFULL;
    g_cpu.gpr[10] = 0xFFFFFFFF12345678ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[8], (uint64_t)(~0x0F0F0F0F0000FFFFULL & 0xFFFFFFFF12345678ULL));
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_SF), 1);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bextr_r10_r8_r9, sizeof bextr_r10_r8_r9);
    g_cpu.gpr[8] = 0x1122334455667788ULL;
    g_cpu.gpr[9] = 0x1020ULL; /* start=32, len=16 -> 0x3344 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[10], 0x3344ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, blsi_r9_r10, sizeof blsi_r9_r10);
    g_cpu.gpr[10] = 0x0000000200000000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[9], 0x0000000200000000ULL);
    CHECK_I64(exec_flag_get(&g_cpu, EXEC_F_CF), 1);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, blsmsk_r9_r10, sizeof blsmsk_r9_r10);
    g_cpu.gpr[10] = 0x0000000100000000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[9], 0x00000001FFFFFFFFULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, blsr_r9_r10, sizeof blsr_r9_r10);
    g_cpu.gpr[10] = 0x0000000300000000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK_I64(g_cpu.gpr[9], 0x0000000200000000ULL);
}

static void phase14_vex3_rejections(void) {
    static const uint8_t andn32[] = {0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t andn_66[] = {0x66, 0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t andn_f2[] = {0xF2, 0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t andn_f3[] = {0xF3, 0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t andn_rex[] = {0x40, 0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t andn_lock[] = {0xF0, 0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t les32[] = {0xC4, 0x03, 0x00}; /* (b1 & 0xC0) != 0xC0 */
    static const uint8_t vex_w1_32[] = {0xC4, 0xE2, 0xF0, 0xF2, 0xC2};
    static const uint8_t vex_l1[] = {0xC4, 0xE2, 0x74, 0xF2, 0xC2};
    static const uint8_t vex_pp1[] = {0xC4, 0xE2, 0x71, 0xF2, 0xC2};
    static const uint8_t vex_mm1[] = {0xC4, 0xE1, 0x70, 0xF2, 0xC2};
    static const uint8_t vex_bad_op[] = {0xC4, 0xE2, 0x70, 0x99, 0xC2};
    static const uint8_t f3_reg0[] = {0xC4, 0xE2, 0x70, 0xF3, 0xC2};
    static const uint8_t f3_reg4[] = {0xC4, 0xE2, 0x70, 0xF3, 0xE2};
    static const uint8_t f3_rex_r[] = {0xC4, 0x62, 0x70, 0xF3, 0xCA}; /* R=0 -> rex_r=1 */
    static const uint8_t vex_trunc1[] = {0xC4, 0xE2};
    static const uint8_t vex_trunc2[] = {0xC4, 0xE2, 0x70};
    static const uint8_t vex_trunc3[] = {0xC4, 0xE2, 0x70, 0xF2};
    static const uint8_t andn_rm[] = {0xC4, 0xE2, 0x70, 0xF2, 0x03};

    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, andn32, sizeof andn32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, andn_66, sizeof andn_66);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, andn_f2, sizeof andn_f2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, andn_f3, sizeof andn_f3);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, andn_rex, sizeof andn_rex);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, andn_lock, sizeof andn_lock);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, les32, sizeof les32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, vex_w1_32, sizeof vex_w1_32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_l1, sizeof vex_l1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_pp1, sizeof vex_pp1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_mm1, sizeof vex_mm1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_bad_op, sizeof vex_bad_op);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f3_reg0, sizeof f3_reg0);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f3_reg4, sizeof f3_reg4);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f3_rex_r, sizeof f3_rex_r);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_trunc1, sizeof vex_trunc1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_trunc2, sizeof vex_trunc2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, vex_trunc3, sizeof vex_trunc3);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);

    /* Out-of-range memory operand rolls back cleanly. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, andn_rm, sizeof andn_rm);
    g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE;
    g_cpu.gpr[EXEC_AX] = 0x1234ULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    CHECK_I64(g_cpu.ip, 0x100);
    CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1234ULL);
}

static void phase14_profile_gating(void) {
    static const uint8_t andn32[] = {0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static const uint8_t bextr32[] = {0xC4, 0xE2, 0x70, 0xF7, 0xC2};
    static const uint8_t blsr32[] = {0xC4, 0xE2, 0x70, 0xF3, 0xCA};
    static const uint8_t f3_reg0[] = {0xC4, 0xE2, 0x70, 0xF3, 0xC2};

    /* sandybridge lacks bmi1 -> #UD; unknown F3 /0 stays UNSUPPORTED (ModRM-first). */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, andn32, sizeof andn32);
    g_cpu.profile = cpu_lookup("sandybridge");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bextr32, sizeof bextr32);
    g_cpu.profile = cpu_lookup("sandybridge");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, blsr32, sizeof blsr32);
    g_cpu.profile = cpu_lookup("sandybridge");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f3_reg0, sizeof f3_reg0);
    g_cpu.profile = cpu_lookup("sandybridge");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* haswell and piledriver have bmi1 -> OK. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, andn32, sizeof andn32);
    g_cpu.profile = cpu_lookup("haswell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, blsr32, sizeof blsr32);
    g_cpu.profile = cpu_lookup("piledriver");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
}

static void phase15_bmi2_32(void) {
    static const uint8_t bzhi32[] = {0xC4, 0xE2, 0x70, 0xF5, 0xC2};         /* bzhi eax, edx, ecx */
    static const uint8_t pext32[] = {0xC4, 0xE2, 0x72, 0xF5, 0xC2};         /* pext eax, ecx, edx */
    static const uint8_t pdep32[] = {0xC4, 0xE2, 0x73, 0xF5, 0xC2};         /* pdep eax, ecx, edx */
    static const uint8_t mulx32[] = {0xC4, 0xE2, 0x73, 0xF6, 0xC2};         /* mulx eax, ecx, edx */
    static const uint8_t mulx32_same[] = {0xC4, 0xE2, 0x7B, 0xF6, 0xC2};    /* mulx eax, eax, edx */
    static const uint8_t shlx32[] = {0xC4, 0xE2, 0x71, 0xF7, 0xC2};         /* shlx eax, edx, ecx */
    static const uint8_t sarx32[] = {0xC4, 0xE2, 0x72, 0xF7, 0xC2};         /* sarx eax, edx, ecx */
    static const uint8_t shrx32[] = {0xC4, 0xE2, 0x73, 0xF7, 0xC2};         /* shrx eax, edx, ecx */
    static const uint8_t rorx32[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC2, 0x04};   /* rorx eax, edx, 4 */
    static const uint8_t rorx32_0[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC2, 0x20}; /* rorx eax, edx, 32 */
    static const uint8_t bzhi32_m[] = {0xC4, 0xE2, 0x70, 0xF5, 0x07}; /* bzhi eax, [edi], ecx */

    /* BZHI: index=8 keeps low byte, CF=0, OF=0, SF=0, ZF=0, AF/PF unchanged */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32, sizeof bzhi32);
    g_cpu.gpr[EXEC_DX] = 0x12345678ULL;
    g_cpu.gpr[EXEC_CX] = 8ULL;
    exec_flag_set(&g_cpu, EXEC_F_AF, 1);
    exec_flag_set(&g_cpu, EXEC_F_PF, 1);
    exec_flag_set(&g_cpu, EXEC_F_OF, 1);
    exec_flag_set(&g_cpu, EXEC_F_CF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x78ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 1);

    /* BZHI: index=0 -> 0, ZF=1, CF=0 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32, sizeof bzhi32);
    g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFULL;
    g_cpu.gpr[EXEC_CX] = 0ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    /* BZHI: index>=32 -> full value, CF=1, SF=1 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32, sizeof bzhi32);
    g_cpu.gpr[EXEC_DX] = 0x80000001ULL;
    g_cpu.gpr[EXEC_CX] = 32ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x80000001ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);

    /* BZHI memory operand */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32_m, sizeof bzhi32_m);
    g_mem[0x200] = 0xAA;
    g_mem[0x201] = 0xBB;
    g_mem[0x202] = 0xCC;
    g_mem[0x203] = 0xDD;
    g_cpu.gpr[EXEC_DI] = 0x200ULL;
    g_cpu.gpr[EXEC_CX] = 16ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xBBAAULL);

    /* PEXT / PDEP (flags unchanged) */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, pext32, sizeof pext32);
    g_cpu.gpr[EXEC_CX] = 0xA5B4C3D2ULL;
    g_cpu.gpr[EXEC_DX] = 0x0F0F0F0FULL;
    exec_flag_set(&g_cpu, EXEC_F_CF, 1);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x5432ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, pdep32, sizeof pdep32);
    g_cpu.gpr[EXEC_CX] = 0x00005432ULL;
    g_cpu.gpr[EXEC_DX] = 0x0F0F0F0FULL;
    exec_flag_set(&g_cpu, EXEC_F_OF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x05040302ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 1);

    /* PEXT/PDEP mask=0 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, pext32, sizeof pext32);
    g_cpu.gpr[EXEC_CX] = 0xFFFFFFFFULL;
    g_cpu.gpr[EXEC_DX] = 0ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0ULL);

    /* MULX 32-bit: 0x80000000 * 4 = 0x00000002_00000000 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mulx32, sizeof mulx32);
    g_cpu.gpr[EXEC_DX] = 0x80000000ULL;
    g_cpu.gpr[EXEC_AX] = 0ULL;
    g_cpu.gpr[EXEC_CX] = 0ULL;
    g_mem[0x104] = 0xC1; /* modrm: eax, ecx, ecx */
    g_cpu.gpr[EXEC_CX] = 4ULL;
    exec_flag_set(&g_cpu, EXEC_F_CF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 2ULL); /* hi */
    CHECK(g_cpu.gpr[EXEC_CX] == 0ULL); /* lo */
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    /* MULX same dest reg: high half wins */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mulx32_same, sizeof mulx32_same);
    g_cpu.gpr[EXEC_DX] = 0x10000000ULL;
    g_mem[0x104] = 0xC2; /* rm=edx (0x10000000) -> 0x01000000_00000000 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x01000000ULL);

    /* SHLX / SARX / SHRX (flags unchanged) */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, shlx32, sizeof shlx32);
    g_cpu.gpr[EXEC_DX] = 0x12345678ULL;
    g_cpu.gpr[EXEC_CX] = 4ULL + 32ULL; /* masked to 4 */
    exec_flag_set(&g_cpu, EXEC_F_CF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x23456780ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, sarx32, sizeof sarx32);
    g_cpu.gpr[EXEC_DX] = 0x80000010ULL;
    g_cpu.gpr[EXEC_CX] = 4ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xF8000001ULL);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, shrx32, sizeof shrx32);
    g_cpu.gpr[EXEC_DX] = 0x80000010ULL;
    g_cpu.gpr[EXEC_CX] = 4ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x08000001ULL);

    /* RORX imm8=4 and imm8=32 (masked to 0) */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, rorx32, sizeof rorx32);
    g_cpu.gpr[EXEC_DX] = 0x12345678ULL;
    exec_flag_set(&g_cpu, EXEC_F_CF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x81234567ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, rorx32_0, sizeof rorx32_0);
    g_cpu.gpr[EXEC_DX] = 0xDEADBEEFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xDEADBEEFULL);
}

static void phase15_bmi2_64(void) {
    static const uint8_t bzhi64[] = {0xC4, 0xE2, 0xF0, 0xF5, 0xC2};       /* bzhi rax, rdx, rcx */
    static const uint8_t pext64[] = {0xC4, 0xE2, 0xF2, 0xF5, 0xC2};       /* pext rax, rcx, rdx */
    static const uint8_t pdep64[] = {0xC4, 0xE2, 0xF3, 0xF5, 0xC2};       /* pdep rax, rcx, rdx */
    static const uint8_t mulx64[] = {0xC4, 0xE2, 0xF3, 0xF6, 0xC2};       /* mulx rax, rcx, rdx */
    static const uint8_t shlx64[] = {0xC4, 0xE2, 0xF1, 0xF7, 0xC2};       /* shlx rax, rdx, rcx */
    static const uint8_t sarx64[] = {0xC4, 0xE2, 0xF2, 0xF7, 0xC2};       /* sarx rax, rdx, rcx */
    static const uint8_t shrx64[] = {0xC4, 0xE2, 0xF3, 0xF7, 0xC2};       /* shrx rax, rdx, rcx */
    static const uint8_t rorx64[] = {0xC4, 0x43, 0xFB, 0xF0, 0xC1, 0x08}; /* rorx r8, r9, 8 */

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bzhi64, sizeof bzhi64);
    g_cpu.gpr[EXEC_DX] = 0xFEDCBA9876543210ULL;
    g_cpu.gpr[EXEC_CX] = 40ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000009876543210ULL);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, pext64, sizeof pext64);
    g_cpu.gpr[EXEC_CX] = 0xFF00AA55FF00AA55ULL;
    g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xFF00AA55FF00AA55ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, pdep64, sizeof pdep64);
    g_cpu.gpr[EXEC_CX] = 0x123456789ABCDEF0ULL;
    g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x123456789ABCDEF0ULL);

    /* MULX 64-bit: 0xFFFFFFFFFFFFFFFF^2 = 0xFFFFFFFFFFFFFFFE_0000000000000001 */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mulx64, sizeof mulx64);
    g_cpu.gpr[EXEC_DX] = 0xFFFFFFFFFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFEULL);
    CHECK(g_cpu.gpr[EXEC_CX] == 0x0000000000000001ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, shlx64, sizeof shlx64);
    g_cpu.gpr[EXEC_DX] = 1ULL;
    g_cpu.gpr[EXEC_CX] = 63ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x8000000000000000ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, sarx64, sizeof sarx64);
    g_cpu.gpr[EXEC_DX] = 0x8000000000000000ULL;
    g_cpu.gpr[EXEC_CX] = 63ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFFFULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, shrx64, sizeof shrx64);
    g_cpu.gpr[EXEC_DX] = 0x8000000000000000ULL;
    g_cpu.gpr[EXEC_CX] = 63ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 1ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rorx64, sizeof rorx64);
    g_cpu.gpr[9] = 0x0102030405060708ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[8] == 0x0801020304050607ULL);
}

static void phase15_bmi2_rejections(void) {
    static const uint8_t andn_pp1[] = {0xC4, 0xE2, 0x71, 0xF2, 0xC2};
    static const uint8_t blsr_pp2[] = {0xC4, 0xE2, 0x72, 0xF3, 0xCA};
    static const uint8_t f5_pp1[] = {0xC4, 0xE2, 0x71, 0xF5, 0xC2};
    static const uint8_t f6_pp0[] = {0xC4, 0xE2, 0x70, 0xF6, 0xC2};
    static const uint8_t f0_3a_pp0[] = {0xC4, 0xE3, 0x78, 0xF0, 0xC2, 0x01};
    static const uint8_t f1_3a_pp3[] = {0xC4, 0xE3, 0x7B, 0xF1, 0xC2, 0x01};
    static const uint8_t rorx_vvvv[] = {0xC4, 0xE3, 0x73, 0xF0, 0xC2, 0x01};
    static const uint8_t rorx_trunc[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC2};
    static const uint8_t bzhi_oob[] = {0xC4, 0xE2, 0x70, 0xF5, 0x07};

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, andn_pp1, sizeof andn_pp1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, blsr_pp2, sizeof blsr_pp2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f5_pp1, sizeof f5_pp1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f6_pp0, sizeof f6_pp0);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f0_3a_pp0, sizeof f0_3a_pp0);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, f1_3a_pp3, sizeof f1_3a_pp3);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rorx_vvvv, sizeof rorx_vvvv);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rorx_trunc, sizeof rorx_trunc);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bzhi_oob, sizeof bzhi_oob);
    g_cpu.gpr[EXEC_DI] = EXEC_MEM_SIZE - 1;
    g_cpu.gpr[EXEC_AX] = 0x1234ULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1234ULL);
}

static void phase15_profile_gating(void) {
    static const uint8_t bzhi32[] = {0xC4, 0xE2, 0x70, 0xF5, 0xC2};
    static const uint8_t mulx32[] = {0xC4, 0xE2, 0x73, 0xF6, 0xC2};
    static const uint8_t rorx32[] = {0xC4, 0xE3, 0x7B, 0xF0, 0xC2, 0x04};
    static const uint8_t rorx_vvvv[] = {0xC4, 0xE3, 0x73, 0xF0, 0xC2, 0x04};

    /* sandybridge (no bmi1/bmi2) and piledriver (bmi1 only) -> #UD */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32, sizeof bzhi32);
    g_cpu.profile = cpu_lookup("sandybridge");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mulx32, sizeof mulx32);
    g_cpu.profile = cpu_lookup("piledriver");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rorx32, sizeof rorx32);
    g_cpu.profile = cpu_lookup("piledriver");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* Invalid vvvv on RORX is rejected before gating. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rorx_vvvv, sizeof rorx_vvvv);
    g_cpu.profile = cpu_lookup("piledriver");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* haswell and zen have bmi2 -> OK. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32, sizeof bzhi32);
    g_cpu.profile = cpu_lookup("haswell");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rorx32, sizeof rorx32);
    g_cpu.profile = cpu_lookup("zen");
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* excavator (AMD Family 15h 4th gen) has bmi2 -> OK. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bzhi32, sizeof bzhi32);
    g_cpu.profile = cpu_lookup("excavator");
    CHECK(exec_step(&g_cpu) == EXEC_OK);
}

static void phase16_fsgsbase_64(void) {
    /* F3 0F AE /0..3: RDFSBASE, RDGSBASE, WRFSBASE, WRGSBASE (SDM Vol.2). */
    static const uint8_t code[] = {
        0xF3, 0x48, 0x0F, 0xAE, 0xD0, /* wrfsbase rax */
        0xF3, 0x48, 0x0F, 0xAE, 0xD9, /* wrgsbase rcx */
        0xF3, 0x48, 0x0F, 0xAE, 0xC2, /* rdfsbase rdx */
        0xF3, 0x48, 0x0F, 0xAE, 0xCB, /* rdgsbase rbx */
        0xF3, 0x0F, 0xAE, 0xD6,       /* wrfsbase esi (32-bit zero-ext) */
        0xF3, 0x0F, 0xAE, 0xC7,       /* rdfsbase edi (32-bit zero-ext) */
        0xF3, 0x41, 0x0F, 0xAE, 0xC0, /* rdfsbase r8d (32-bit zero-ext) */
        0xF3, 0x4D, 0x0F, 0xAE, 0xC9, /* rdgsbase r9 (64-bit, REX.R ignored) */
        0xF3, 0x41, 0x0F, 0xAE, 0xDA, /* wrgsbase r10d (32-bit zero-ext) */
        0xF3, 0x41, 0x0F, 0xAE, 0xCB, /* rdgsbase r11d (32-bit zero-ext) */
    };
    uint16_t orig_flags;
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_ZF) | (1u << EXEC_F_SF) | (1u << EXEC_F_OF);
    orig_flags = (uint16_t)g_cpu.flags;
    g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
    g_cpu.gpr[EXEC_CX] = 0x99AABBCCDDEEFF00ULL;
    g_cpu.gpr[EXEC_SI] = 0xAABBCCDD12345678ULL;
    g_cpu.gpr[EXEC_DI] = 0xFFFFFFFFFFFFFFFFULL;
    g_cpu.gpr[8] = 0xDEADULL;
    g_cpu.gpr[9] = 0xBEEFULL;
    g_cpu.gpr[10] = 0x0102030405060708ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.fs_base == 0x1122334455667788ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gs_base == 0x99AABBCCDDEEFF00ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DX] == 0x1122334455667788ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x99AABBCCDDEEFF00ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.fs_base == 0x0000000012345678ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x0000000012345678ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* rdfsbase r8d (32-bit) */
    CHECK(g_cpu.gpr[8] == 0x0000000012345678ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* rdgsbase r9 (64-bit, REX.R ignored) */
    CHECK(g_cpu.gpr[9] == 0x99AABBCCDDEEFF00ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* wrgsbase r10d (32-bit) */
    CHECK(g_cpu.gs_base == 0x0000000005060708ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* rdgsbase r11d (32-bit) */
    CHECK(g_cpu.gpr[11] == 0x0000000005060708ULL);
    CHECK(g_cpu.flags == orig_flags);
}

static void phase16_fsgs_overrides_64(void) {
    static const uint8_t code[] = {
        0x64, 0x48, 0x89, 0x03,                                     /* mov [fs:rbx], rax */
        0x64, 0x48, 0x8B, 0x13,                                     /* mov rdx, [fs:rbx] */
        0x65, 0x48, 0x89, 0x0B,                                     /* mov [gs:rbx], rcx */
        0x65, 0x48, 0x8B, 0x33,                                     /* mov rsi, [gs:rbx] */
        0x64, 0xA0, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* mov al, [fs:2] */
        0x64, 0x65, 0x48, 0x8B, 0x3B, /* last prefix wins: mov rdi, [gs:rbx] */
        0x64, 0x48, 0x8B, 0x03,       /* OOB read: mov rax, [fs:rbx] */
    };
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.fs_base = 0x2000ULL;
    g_cpu.gs_base = 0x3000ULL;
    g_cpu.gpr[EXEC_BX] = 0x10ULL;
    g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
    g_cpu.gpr[EXEC_CX] = 0xA1B2C3D4E5F60718ULL;
    g_mem[0x2002] = 0x5A;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DX] == 0x1122334455667788ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SI] == 0xA1B2C3D4E5F60718ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.gpr[EXEC_AX] & 0xFFULL) == 0x5AULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DI] == 0xA1B2C3D4E5F60718ULL);

    g_cpu.fs_base = EXEC_MEM_SIZE;
    g_cpu.gpr[EXEC_AX] = 0xCAFEBABEULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xCAFEBABEULL);
}

static void phase16_rejections(void) {
    static const uint8_t rdfsbase32[] = {0xF3, 0x0F, 0xAE, 0xC0};
    static const uint8_t wrfsbase_trunc[] = {0xF3, 0x48, 0x0F, 0xAE};
    static const uint8_t fs_override32[] = {0x64, 0x89, 0x03};

    /* 32-bit and 16-bit modes reject FSGSBASE with EXEC_ERR_UNSUPPORTED. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, rdfsbase32, sizeof rdfsbase32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, rdfsbase32, sizeof rdfsbase32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* 32-bit mode keeps rejecting 0x64/0x65 segment override prefixes. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, fs_override32, sizeof fs_override32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* Truncation takes precedence over profile gating. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, wrfsbase_trunc, sizeof wrfsbase_trunc);
    g_cpu.profile = cpu_lookup("core2");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
}

static void phase16_profile_gating(void) {
    static const uint8_t rdfsbase64[] = {0xF3, 0x48, 0x0F, 0xAE, 0xC0};
    static const uint8_t wrgsbase64[] = {0xF3, 0x48, 0x0F, 0xAE, 0xDA};

    /* sandybridge lacks fsgsbase -> #UD */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rdfsbase64, sizeof rdfsbase64);
    g_cpu.profile = cpu_lookup("sandybridge");
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* fsgsbase and excavator carry CPU_FEAT_FSGSBASE -> OK */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, wrgsbase64, sizeof wrgsbase64);
    g_cpu.profile = cpu_lookup("excavator");
    g_cpu.gpr[EXEC_DX] = 0x4000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gs_base == 0x4000ULL);
}

static void exec_moffs_a0_a3(void) {
    /* 16-bit segmented: exact inbox repro (C6 06 81 10 42; A0 81 10; F4). */
    {
        static const uint8_t code[] = {
            0xC6, 0x06, 0x81, 0x10, 0x42, /* mov byte [0x1081], 0x42 */
            0xA0, 0x81, 0x10,             /* mov al, [0x1081] */
            0xF4,                         /* hlt */
        };
        setup_seg(0x1000, code, sizeof code, 1);
        g_cpu.seg[0] /* CS */ = 0;
        g_cpu.seg[1] /* DS */ = 0;
        g_cpu.gpr[EXEC_AX] = 0xAA00;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xAA42); /* AH preserved */
        CHECK_I64(g_cpu.ip, 0x1008);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.halted);
    }
    /* 16-bit segmented: A0/A1/A2/A3 with DS default and ES segment override. */
    {
        static const uint8_t code[] = {
            0xA2, 0x00, 0x02,       /* mov [0x0200], al */
            0xA3, 0x02, 0x02,       /* mov [0x0202], ax */
            0x26, 0xA0, 0x04, 0x02, /* mov al, es:[0x0204] */
            0x26, 0xA1, 0x06, 0x02, /* mov ax, es:[0x0206] */
            0x26, 0xA2, 0x08, 0x02, /* mov es:[0x0208], al */
        };
        setup_seg(0x1000, code, sizeof code, 1);
        g_cpu.seg[0] /* CS */ = 0;
        g_cpu.seg[1] /* DS */ = 0x0100; /* linear 0x1000 */
        g_cpu.seg[2] /* ES */ = 0x0200; /* linear 0x2000 */
        g_cpu.gpr[EXEC_AX] = 0x3412;
        g_seg_mem[0x2204] = 0x7E;
        g_seg_mem[0x2206] = 0xCD;
        g_seg_mem[0x2207] = 0xAB;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0x1200], 0x12);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0x1202], 0x12);
        CHECK_I64(g_seg_mem[0x1203], 0x34);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x347E);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xABCD);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_seg_mem[0x2208], 0xCD);
        CHECK_I64(g_cpu.ip, 0x1012);
    }
    /* 16-bit flat: A0/A1/A2/A3 round-trip. */
    {
        static const uint8_t code[] = {
            0xA2, 0x50, 0x02, /* mov [0x0250], al */
            0xA3, 0x52, 0x02, /* mov [0x0252], ax */
            0xA0, 0x50, 0x02, /* mov al, [0x0250] */
            0xA1, 0x52, 0x02, /* mov ax, [0x0252] */
        };
        setup(0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xBEEF;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x0250], 0xEF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x0252], 0xEF);
        CHECK_I64(g_mem[0x0253], 0xBE);
        g_cpu.gpr[EXEC_AX] = 0x1100;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x11EF);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xBEEF);
    }
    /* 32-bit flat: moffs32 and 0x66 operand-size override. */
    {
        static const uint8_t code[] = {
            0xA3, 0x00, 0x20, 0x00, 0x00,       /* mov [0x2000], eax */
            0xA2, 0x04, 0x20, 0x00, 0x00,       /* mov [0x2004], al */
            0xA1, 0x00, 0x20, 0x00, 0x00,       /* mov eax, [0x2000] */
            0xA0, 0x04, 0x20, 0x00, 0x00,       /* mov al, [0x2004] */
            0x66, 0xA3, 0x06, 0x20, 0x00, 0x00, /* mov [0x2006], ax */
            0x66, 0xA1, 0x06, 0x20, 0x00, 0x00, /* mov ax, [0x2006] */
        };
        setup_bits(32, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x12345678u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2004], 0x78);
        g_cpu.gpr[EXEC_AX] = 0x99999900u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x12345678u);
        g_cpu.gpr[EXEC_AX] = 0xAABBCC00u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0xAABBCC78u);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2006], 0x78);
        CHECK_I64(g_mem[0x2007], 0xCC);
        g_cpu.gpr[EXEC_AX] = 0x11220000u;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_cpu.gpr[EXEC_AX], 0x1122CC78u);
    }
    /* 64-bit flat: moffs64 with AL, EAX, and REX.W RAX. */
    {
        static const uint8_t code[] = {
            0x48, 0xA3, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* mov [0x2000], rax */
            0x48, 0xA1, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* mov rax, [0x2000] */
            0xA0, 0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,       /* mov al, [0x2000] */
            0xA2, 0x08, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,       /* mov [0x2008], al */
            0xA3, 0x10, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,       /* mov [0x2010], eax */
            0xA1, 0x10, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,       /* mov eax, [0x2010] */
        };
        setup_bits(64, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        g_cpu.gpr[EXEC_AX] = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x1122334455667788ULL);
        g_cpu.gpr[EXEC_AX] = 0x0102030405060700ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x0102030405060788ULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64(g_mem[0x2008], 0x88);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFF00000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX],
                  (int64_t)0x0000000005060788ULL); /* 32-bit write zero-extends RAX (ADR-0300) */
    }
    /* Error paths: truncated, out-of-range, LOCK, and REP leave state unchanged. */
    {
        static const uint8_t trunc[] = {0xA0, 0x81};
        static const uint8_t lock_a0[] = {0xF0, 0xA0, 0x00, 0x02};
        static const uint8_t rep_a0[] = {0xF3, 0xA0, 0x00, 0x02};
        ExecCpu before;

        setup_seg(0x1000, trunc, sizeof trunc, 1);
        g_cpu.seg[0] = 0;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
        CHECK(memcmp(&g_cpu, &before, sizeof before) == 0);

        setup_seg(0x1000, lock_a0, sizeof lock_a0, 1);
        g_cpu.seg[0] = 0;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&g_cpu, &before, sizeof before) == 0);

        setup_seg(0x1000, rep_a0, sizeof rep_a0, 1);
        g_cpu.seg[0] = 0;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(memcmp(&g_cpu, &before, sizeof before) == 0);
    }
    {
        static const uint8_t oob[] = {0xA0, 0xFF, 0xFF};
        ExecCpu before;
        setup_seg(0x1000, oob, sizeof oob, 1);
        g_cpu.seg[0] = 0;
        g_cpu.seg[1] = 0xFFFF; /* linear 0x10FFEF >= mem_size (0x100000) */
        g_cpu.mem_size = 0x100000;
        before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&g_cpu, &before, sizeof before) == 0);
    }
}

static void exec_reg8_preserve_upper(void) {
    /* Intel SDM Vol. 1 §3.4.1.1: 8-bit high-byte writes (AH/CH/DH/BH) must
     * preserve bits 0..7 AND bits 16..63 in 32-bit and 64-bit modes. */
    {
        static const uint8_t code[] = {
            0xB4, 0x99,       /* mov ah, 0x99 */
            0x80, 0xC5, 0x02, /* add ch, 0x02 */
            0x0F, 0x95, 0xC6, /* setnz dh (ch became 0x13 != 0 -> ZF=0 -> dh=1) */
            0x86, 0xE7,       /* xchg ah, bh (r8=4 ah, rm=7 bh -> 0x86 0xE7) */
        };
        setup_bits(32, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344u;
        g_cpu.gpr[EXEC_CX] = 0x55661177u;
        g_cpu.gpr[EXEC_DX] = 0x8899AA55u;
        g_cpu.gpr[EXEC_BX] = 0xCCDDEEFFu;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x11229944u);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_CX], (int64_t)0x55661377u);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_DX], (int64_t)0x88990155u);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x1122EE44u);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_BX], (int64_t)0xCCDD99FFu);
    }
    {
        static const uint8_t code[] = {
            0xB4, 0xAB,       /* mov ah, 0xAB */
            0x80, 0xC5, 0x01, /* add ch, 0x01 */
            0x0F, 0x95, 0xC6, /* setnz dh */
            0x86, 0xE7,       /* xchg ah, bh */
        };
        setup_bits(64, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0102030405060708ULL;
        g_cpu.gpr[EXEC_CX] = 0x1112131415161718ULL;
        g_cpu.gpr[EXEC_DX] = 0x2122232425262728ULL;
        g_cpu.gpr[EXEC_BX] = 0x3132333435363738ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x010203040506AB08ULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_CX], (int64_t)0x1112131415161818ULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_DX], (int64_t)0x2122232425260128ULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x0102030405063708ULL);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_BX], (int64_t)0x313233343536AB38ULL);
    }
}

static void exec_pop_sp(void) {
    /* Intel SDM Vol. 2B POP: read [SP], increment SP, then write dst so
     * POP SP/ESP/RSP (0x5C) keeps the popped value instead of sp + step. */
    {
        static const uint8_t code[] = {0x5C}; /* pop sp */
        setup_bits(16, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0x2000;
        g_mem[0x2000] = 0x34;
        g_mem[0x2001] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_SP], 0x1234);
    }
    {
        static const uint8_t code[] = {0x5C}; /* pop esp */
        setup_bits(32, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0x2000;
        g_mem[0x2000] = 0x78;
        g_mem[0x2001] = 0x56;
        g_mem[0x2002] = 0x34;
        g_mem[0x2003] = 0x12;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_SP], (int64_t)0x12345678u);
    }
    {
        static const uint8_t code[] = {
            0x5C,       /* pop rsp */
            0x41, 0x5C, /* pop r12 */
            0x66, 0x5C, /* pop sp (16-bit operand size) */
        };
        setup_bits(64, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_SP] = 0x2000;
        /* [0x2000] = 0x0000000000003000 (new RSP) */
        g_mem[0x2000] = 0x00;
        g_mem[0x2001] = 0x30;
        /* [0x3000] = 0x1122334455667788 (new R12) */
        g_mem[0x3000] = 0x88;
        g_mem[0x3001] = 0x77;
        g_mem[0x3002] = 0x66;
        g_mem[0x3003] = 0x55;
        g_mem[0x3004] = 0x44;
        g_mem[0x3005] = 0x33;
        g_mem[0x3006] = 0x22;
        g_mem[0x3007] = 0x11;
        /* [0x3008] = 0x4455 (new SP) */
        g_mem[0x3008] = 0x55;
        g_mem[0x3009] = 0x44;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_SP], 0x3000);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[12], (int64_t)0x1122334455667788ULL);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_SP], 0x3008);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_SP], 0x4455);
    }
}

static void exec_cmovcc_false_zero_extend(void) {
    /* Intel SDM Vol. 2A CMOVcc: in 64-bit mode with 32-bit operand size,
     * DEST[63:32] is zeroed even when the condition is false (ADR-0300). */
    {
        static const uint8_t code[] = {
            0x0F, 0x45, 0x03,       /* cmovnz eax, dword [rbx] */
            0x45, 0x0F, 0x44, 0xC1, /* cmovz r8d, r9d */
            0x48, 0x0F, 0x44, 0xC3, /* cmovz rax, rbx (64-bit: unchanged) */
            0x66, 0x0F, 0x44, 0xC3, /* cmovz ax, bx (16-bit: upper bits unchanged) */
        };
        setup_bits(64, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
        g_cpu.gpr[EXEC_BX] = 0x3000;
        g_cpu.gpr[8] = 0xAABBCCDDEEFF0011ULL;
        g_cpu.gpr[9] = 0x123456789ABCDEF0ULL;
        g_mem[0x3000] = 0xDE;
        g_mem[0x3001] = 0xAD;
        g_mem[0x3002] = 0xBE;
        g_mem[0x3003] = 0xEF;
        g_cpu.flags = fl(EXEC_F_ZF); /* cmovnz false */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x0000000055667788ULL);

        g_cpu.flags = 0; /* cmovz false */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[8], (int64_t)0x00000000EEFF0011ULL);

        g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
        g_cpu.flags = 0; /* cmovz false, 64-bit */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x1122334455667788ULL);

        g_cpu.flags = 0; /* cmovz false, 16-bit */
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x1122334455667788ULL);
    }
}

static void exec_xadd_self_alias(void) {
    /* Intel SDM Vol. 2C XADD: SRC := old_DEST; DEST := TEMP. When SRC and DEST
     * name the same register, the sum must win. */
    {
        static const uint8_t code[] = {
            0x0F, 0xC0, 0xC0, /* xadd al, al */
            0x0F, 0xC1, 0xC0, /* xadd ax, ax */
        };
        setup_bits(16, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x1205;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 0x120A);
        g_cpu.gpr[EXEC_AX] = 0x0123;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 0x0246);
    }
    {
        static const uint8_t code[] = {0x0F, 0xC1, 0xC0}; /* xadd eax, eax */
        setup_bits(32, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 5;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 10);
    }
    {
        static const uint8_t code[] = {
            0x0F, 0xC1, 0xC0,       /* xadd eax, eax (zero-extends RAX) */
            0x48, 0x0F, 0xC1, 0xC0, /* xadd rax, rax */
        };
        setup_bits(64, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0xFFFFFFFF00000005ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 10);
        g_cpu.gpr[EXEC_AX] = 0x0102030405060708ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], (int64_t)0x020406080A0C0E10ULL);
    }
}

static void exec_rol_ror_mod(void) {
    /* Intel SDM Vol. 2B ROL/ROR: tempCOUNT = (COUNT & countMASK) MOD size.
     * For 8-bit/16-bit operands, multiples of size leave flags unchanged and
     * size + 1 updates OF (same rule as RCL/RCR mod size + 1). */
    {
        static const uint8_t code[] = {
            0xC0, 0xC0, 0x08, /* rol al, 8 -> count 0, CF stays 0 */
            0xC0, 0xC8, 0x08, /* ror al, 8 -> count 0, CF stays 0 */
            0xC0, 0xC0, 0x09, /* rol al, 9 -> count 1, 0x80 -> 0x01, CF=1, OF=1 */
            0xC1, 0xC8, 0x10, /* ror ax, 16 -> count 0, CF stays 0 */
        };
        setup_bits(16, 0x0100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x0080;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 0x0080);
        CHECK_I64(g_cpu.flags, 0);

        g_cpu.gpr[EXEC_AX] = 0x0001;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 0x0001);
        CHECK_I64(g_cpu.flags, 0);

        g_cpu.gpr[EXEC_AX] = 0x0080;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 0x0001);
        CHECK_I64(g_cpu.flags, fl(EXEC_F_CF) | fl(EXEC_F_OF));

        g_cpu.gpr[EXEC_AX] = 0x0001;
        g_cpu.flags = 0;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK_I64((int64_t)g_cpu.gpr[EXEC_AX], 0x0001);
        CHECK_I64(g_cpu.flags, 0);
    }
}

static void exec32_sp_and_ea_wrap(void) {
    /* BUG-086: 32-bit stack operations must wrap ESP modulo 2^32 (sp_w == 4). */
    {
        static const uint8_t code[] = {
            0x50,             /* push eax */
            0x58,             /* pop eax */
            0xC2, 0x04, 0x00, /* ret 4 */
            0x9C,             /* pushfd */
            0x9D              /* popfd */
        };
        setup_bits(32, 0x100, code, sizeof code);
        g_cpu.gpr[EXEC_AX] = 0x11223344ULL;
        g_cpu.gpr[EXEC_SP] = 0x00000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFCULL);

        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0x00000000ULL);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x11223344ULL);

        /* RET 4 from ESP=0xFFFFFFFC wraps to 0x00000004 (not 0x100000004). */
        g_cpu.gpr[EXEC_SP] = 0xFFFFFFFCULL;
        g_mem[0xFFFC] = 0x05;
        g_mem[0xFFFD] = 0x01;
        g_mem[0xFFFE] = 0x00;
        g_mem[0xFFFF] = 0x00;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0x00000004ULL);
        CHECK(g_cpu.ip == 0x105ULL);

        /* PUSHFD from ESP=0x00000000 wraps to 0xFFFFFFFC. */
        g_cpu.gpr[EXEC_SP] = 0x00000000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFFFFFCULL);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_SP] == 0x00000000ULL);
    }

    /* BUG-087: 32-bit ModRM effective addresses must wrap modulo 2^32. */
    {
        static const uint8_t code[] = {
            0x8B, 0x03,            /* mov eax, [ebx] */
            0x8B, 0x44, 0x4B, 0x04 /* mov eax, [ebx + ecx*2 + 4] */
        };
        setup_flat_mem(32, 0x100, g_mem, sizeof g_mem, code, sizeof code);
        g_mem[0x2000] = 0x78;
        g_mem[0x2001] = 0x56;
        g_mem[0x2002] = 0x34;
        g_mem[0x2003] = 0x12;

        g_cpu.gpr[EXEC_BX] = 0x0000000100002000ULL;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x12345678ULL);

        /* 0xFFFFFFFF00001FF8 + 2*2 + 4 == 0x2000 mod 2^32. */
        g_cpu.gpr[EXEC_AX] = 0;
        g_cpu.gpr[EXEC_BX] = 0xFFFFFFFF00001FF8ULL;
        g_cpu.gpr[EXEC_CX] = 2;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0x12345678ULL);
    }
}

static void put_le64_p17(uint8_t *mem, uint64_t addr, uint64_t v) {
    int i;
    for (i = 0; i < 8; i++) {
        mem[addr + (uint64_t)i] = (uint8_t)(v >> (i * 8));
    }
}

static uint64_t get_le64_p17(const uint8_t *mem, uint64_t addr) {
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; i++) {
        v |= (uint64_t)mem[addr + (uint64_t)i] << (i * 8);
    }
    return v;
}

static void phase17_indirect_call_jmp(void) {
    /* ADR-0317 D1: FF /2 (CALL r/m) and FF /4 (JMP r/m) in 64/32/16-bit modes. */
    static const uint8_t code64[] = {
        0xFF, 0xD0,       /* call rax (+2 -> ret 0x102) */
        0x90,             /* nop (0x102) */
        0xFF, 0x13,       /* call qword [rbx] (+2 -> ret 0x105) */
        0xFF, 0xE1,       /* jmp rcx (0x105) */
        0xFF, 0x24, 0xF3, /* jmp qword [rbx+rsi*8] */
        0x66, 0xFF, 0xE2, /* jmp dx (16-bit masked target) */
    };
    static const uint8_t code16[] = {
        0xFF,
        0xD0, /* call ax (+2 -> ret 0x102) */
        0xFF,
        0x27, /* jmp word [bx] */
    };
    static const uint8_t code32[] = {
        0xFF,
        0xD0, /* call eax */
        0xFF,
        0xE1, /* jmp ecx */
    };
    uint16_t orig_flags;
    uint64_t v = 0;
    ExecCpu snap;

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, code64, sizeof code64);
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_ZF);
    orig_flags = (uint16_t)g_cpu.flags;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    g_cpu.gpr[EXEC_AX] = 0x103;
    g_cpu.gpr[EXEC_BX] = 0x2000;
    g_cpu.gpr[EXEC_CX] = 0x107;
    g_cpu.gpr[EXEC_SI] = 2;
    g_cpu.gpr[EXEC_DX] = 0x000012345678010AULL;
    put_le64_p17(g_mem, 0x2000, 0x105);
    put_le64_p17(g_mem, 0x2010, 0x10A);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* call rax */
    CHECK(g_cpu.ip == 0x103);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FF8);
    CHECK(get_le64_p17(g_mem, 0x3FF8) == 0x102);
    CHECK(g_cpu.flags == orig_flags);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* call qword [rbx] */
    CHECK(g_cpu.ip == 0x105);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FF0);
    CHECK(get_le64_p17(g_mem, 0x3FF0) == 0x105);
    CHECK(g_cpu.flags == orig_flags);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* jmp rcx */
    CHECK(g_cpu.ip == 0x107);
    CHECK(g_cpu.flags == orig_flags);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* jmp qword [rbx+rsi*8] */
    CHECK(g_cpu.ip == 0x10A);
    CHECK(g_cpu.flags == orig_flags);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* 66 jmp dx */
    CHECK(g_cpu.ip == 0x010A);
    CHECK(g_cpu.flags == orig_flags);

    /* Stack bounds failure on CALL r/m rolls back IP and SP. */
    g_cpu.ip = 0x100;
    g_cpu.gpr[EXEC_SP] = 0x4;
    snap = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    CHECK(g_cpu.ip == snap.ip);
    CHECK(g_cpu.gpr[EXEC_SP] == snap.gpr[EXEC_SP]);

    /* 16-bit segmented CALL/JMP uses SS for stack and DS for [bx]. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, code16, sizeof code16);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0;     /* CS */
    g_cpu.seg[1] = 0x100; /* DS -> linear 0x1000 */
    g_cpu.seg[3] = 0x200; /* SS -> linear 0x2000 */
    g_cpu.gpr[EXEC_SP] = 0x0010;
    g_cpu.gpr[EXEC_AX] = 0x0102;
    g_cpu.gpr[EXEC_BX] = 0x0020;
    g_mem[0x1020] = 0x00;
    g_mem[0x1021] = 0x03;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0102);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x000E);
    CHECK(g_mem[0x200E] == 0x02 && g_mem[0x200F] == 0x01);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0300);

    /* 32-bit CALL/JMP. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, code32, sizeof code32);
    g_cpu.gpr[EXEC_SP] = 0x3000;
    g_cpu.gpr[EXEC_AX] = 0x0102;
    g_cpu.gpr[EXEC_CX] = 0x0200;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0102);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x2FFC);
    v = (uint32_t)g_mem[0x2FFC] | ((uint32_t)g_mem[0x2FFD] << 8) | ((uint32_t)g_mem[0x2FFE] << 16) |
        ((uint32_t)g_mem[0x2FFF] << 24);
    CHECK(v == 0x0102);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0200);
}

static void phase17_push_pop_rm(void) {
    /* ADR-0317 D1/D2: FF /6 (PUSH r/m) and 8F /0 (POP r/m), incl. [rsp] ordering. */
    static const uint8_t code64[] = {
        0xFF, 0x33,       /* push qword [rbx] */
        0xFF, 0x34, 0x24, /* push qword [rsp] (reads pre-decrement slot) */
        0x8F, 0x04, 0x24, /* pop qword [rsp] (stores at post-increment RSP) */
        0x8F, 0x43, 0x08, /* pop qword [rbx+8] */
        0xFF, 0xF0,       /* push rax (r/m reg form) */
        0x8F, 0xC1,       /* pop rcx (r/m reg form) */
    };
    static const uint8_t trunc8f[] = {0x8F, 0x04}; /* missing SIB */
    uint16_t orig_flags;
    ExecCpu snap;

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, code64, sizeof code64);
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_OF);
    orig_flags = (uint16_t)g_cpu.flags;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    g_cpu.gpr[EXEC_BX] = 0x2000;
    g_cpu.gpr[EXEC_AX] = 0xCAFEBABE12345678ULL;
    put_le64_p17(g_mem, 0x2000, 0x1122334455667788ULL);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* push [rbx] */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FF8);
    CHECK(get_le64_p17(g_mem, 0x3FF8) == 0x1122334455667788ULL);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* push [rsp] */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FF0);
    CHECK(get_le64_p17(g_mem, 0x3FF0) == 0x1122334455667788ULL);

    put_le64_p17(g_mem, 0x3FF0, 0xAAAABBBBCCCCDDDDULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* pop [rsp] -> stores at 0x3FF8 */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FF8);
    CHECK(get_le64_p17(g_mem, 0x3FF8) == 0xAAAABBBBCCCCDDDDULL);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* pop [rbx+8] */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x4000);
    CHECK(get_le64_p17(g_mem, 0x2008) == 0xAAAABBBBCCCCDDDDULL);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* push rax */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FF8);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* pop rcx */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x4000);
    CHECK(g_cpu.gpr[EXEC_CX] == 0xCAFEBABE12345678ULL);
    CHECK(g_cpu.flags == orig_flags);

    /* Truncated 8F ModRM reports EXEC_ERR_TRUNCATED even with out-of-range SP. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, trunc8f, sizeof trunc8f);
    g_cpu.gpr[EXEC_SP] = EXEC_MEM_SIZE + 16;
    snap = g_cpu;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    CHECK(g_cpu.ip == snap.ip);
}

static void phase17_movsxd(void) {
    /* ADR-0317 D3: 0x63 MOVSXD (64-bit mode only). */
    static const uint8_t code64[] = {
        0x48, 0x63, 0xC1, /* movsxd rax, ecx */
        0x48, 0x63, 0x13, /* movsxd rdx, dword [rbx] */
        0x63, 0xF1,       /* movsxd esi, ecx (no REX.W: zero-extend to 64) */
        0x66, 0x63, 0xF9, /* movsxd di, cx (66 no REX.W: keep upper 48 bits) */
        0x4C, 0x63, 0xC1, /* movsxd r8, ecx */
    };
    static const uint8_t arpl[] = {0x63, 0xC1};
    uint16_t orig_flags;

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, code64, sizeof code64);
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_ZF);
    orig_flags = (uint16_t)g_cpu.flags;
    g_cpu.gpr[EXEC_CX] = 0x00000000FFFFFFF0ULL; /* -16 */
    g_cpu.gpr[EXEC_BX] = 0x2000;
    put_le64_p17(g_mem, 0x2000, 0x0000000080000001ULL);
    g_cpu.gpr[EXEC_SI] = 0xFFFFFFFFFFFFFFFFULL;
    g_cpu.gpr[EXEC_DI] = 0x123456789ABC0000ULL;

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xFFFFFFFFFFFFFFF0ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DX] == 0xFFFFFFFF80000001ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SI] == 0x00000000FFFFFFF0ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x123456789ABCFFF0ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[8] == 0xFFFFFFFFFFFFFFF0ULL);
    CHECK(g_cpu.flags == orig_flags);

    /* 16-bit and 32-bit 0x63 (ARPL) stay unsupported. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, arpl, sizeof arpl);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, arpl, sizeof arpl);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase17_rejections(void) {
    /* ADR-0317: reject far FF /3 /5, FF /7, 8F /1..7, REX.R on FF/8F, and LOCK. */
    static const uint8_t cases[][4] = {
        {0xFF, 0x1B},             /* call far [rbx] (/3) */
        {0xFF, 0x2B},             /* jmp far [rbx] (/5) */
        {0xFF, 0x3B},             /* FF /7 */
        {0x44, 0xFF, 0xD0},       /* REX.R + FF /2 */
        {0x8F, 0x0B},             /* 8F /1 */
        {0x44, 0x8F, 0x03},       /* REX.R + 8F /0 */
        {0xF0, 0xFF, 0xD0},       /* LOCK call rax */
        {0xF0, 0xFF, 0xE0},       /* LOCK jmp rax */
        {0xF0, 0xFF, 0x33},       /* LOCK push [rbx] */
        {0xF0, 0x8F, 0x03},       /* LOCK pop [rbx] */
        {0xF0, 0x48, 0x63, 0xC1}, /* LOCK movsxd rax, ecx */
    };
    size_t i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        ExecCpu snap;
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cases[i], 4);
        g_cpu.gpr[EXEC_BX] = 0x2000;
        g_cpu.gpr[EXEC_SP] = 0x4000;
        snap = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        CHECK(g_cpu.ip == snap.ip);
        CHECK(g_cpu.gpr[EXEC_SP] == snap.gpr[EXEC_SP]);
    }
}

static void phase18_addr67_modrm(void) {
    /* ADR-0318 D1/D2: 0x67 address-size override across 64/32/16-bit ModRM/SIB. */
    /* 64-bit: 67 8B 44 8B 08  mov eax, [ebx+ecx*4+8] (upper 32 bits of RBX/RCX ignored) */
    static const uint8_t m64_sib[] = {0x67, 0x8B, 0x44, 0x8B, 0x08};
    /* 64-bit: 67 67 8B 44 8B 08  repeated 0x67 is idempotent */
    static const uint8_t m64_dup[] = {0x67, 0x67, 0x8B, 0x44, 0x8B, 0x08};
    /* 64-bit: 67 8B 05 00 01 00 00  mov eax, [eip+0x100] (next_rip = 0x107) */
    static const uint8_t m64_eip[] = {0x67, 0x8B, 0x05, 0x00, 0x01, 0x00, 0x00};
    /* 64-bit: 64 67 8B 03  mov eax, fs:[ebx] (fs_base added after 32-bit truncation) */
    static const uint8_t m64_fs[] = {0x64, 0x67, 0x8B, 0x03};
    /* 32-bit: 67 8B 00  mov eax, [bx+si] */
    static const uint8_t m32_a16[] = {0x67, 0x8B, 0x00};
    /* 32-bit: 67 8B 1E 00 20  mov ebx, [0x2000] */
    static const uint8_t m32_disp16[] = {0x67, 0x8B, 0x1E, 0x00, 0x20};
    /* 16-bit: 67 8B 43 04  mov ax, [ebx+4] */
    static const uint8_t m16_a32[] = {0x67, 0x8B, 0x43, 0x04};
    /* 16-bit segmented: 67 8B 03  mov ax, [ebx] (offset > 0xFFFF -> EXEC_ERR_MEM_RANGE) */
    static const uint8_t m16_seg_lim[] = {0x67, 0x8B, 0x03};

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, m64_sib, sizeof m64_sib);
    g_cpu.gpr[EXEC_BX] = 0xFFFFFFFF00001000ULL;
    g_cpu.gpr[EXEC_CX] = 0x1234567800000002ULL;
    put_le64_p17(g_mem, 0x1010, 0x00000000DEADBEEFULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x00000000DEADBEEFULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, m64_dup, sizeof m64_dup);
    g_cpu.gpr[EXEC_BX] = 0xFFFFFFFF00001000ULL;
    g_cpu.gpr[EXEC_CX] = 0x0000000000000002ULL;
    put_le64_p17(g_mem, 0x1010, 0x00000000CAFEBABEULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x00000000CAFEBABEULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, m64_eip, sizeof m64_eip);
    put_le64_p17(g_mem, 0x207, 0x0000000011223344ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000011223344ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, m64_fs, sizeof m64_fs);
    g_cpu.fs_base = 0x2000;
    g_cpu.gpr[EXEC_BX] = 0xFFFFFFFF00000100ULL;
    put_le64_p17(g_mem, 0x2100, 0x0000000055667788ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000055667788ULL);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, m32_a16, sizeof m32_a16);
    g_cpu.gpr[EXEC_BX] = 0xFFFF1000ULL;
    g_cpu.gpr[EXEC_SI] = 0xAAAA0200ULL;
    put_le64_p17(g_mem, 0x1200, 0x0000000089ABCDEFULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000089ABCDEFULL);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, m32_disp16, sizeof m32_disp16);
    put_le64_p17(g_mem, 0x2000, 0x0000000044332211ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x0000000044332211ULL);

    /* 16-bit flat mode with >64 KiB linear address via 0x67 */
    {
        static uint8_t big_mem[0x20000];
        memset(big_mem, 0, sizeof big_mem);
        setup_flat_mem(16, 0x100, big_mem, sizeof big_mem, m16_a32, sizeof m16_a32);
        g_cpu.gpr[EXEC_BX] = 0x12000ULL;
        big_mem[0x12004] = 0xCD;
        big_mem[0x12005] = 0xAB;
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.gpr[EXEC_AX] == 0xABCDULL);
    }

    /* 16-bit segmented mode enforces 64 KiB limit for addr_w == 4 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, m16_seg_lim, sizeof m16_seg_lim);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0000;
    g_cpu.gpr[EXEC_BX] = 0x10000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    g_cpu.gpr[EXEC_BX] = 0x2000ULL;
    g_mem[0x2000] = 0x34;
    g_mem[0x2001] = 0x12;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1234ULL);
}

static void phase18_addr67_non_modrm(void) {
    /* ADR-0318 D3: moffs, strings, XLAT, LOOPcc, JCXZ/JECXZ with 0x67. */
    /* 64-bit: 67 A1 00 20 00 00  mov eax, [0x2000] (32-bit moffs) */
    static const uint8_t moffs64[] = {0x67, 0xA1, 0x00, 0x20, 0x00, 0x00};
    /* 64-bit: 64 67 A1 00 01 00 00  mov eax, fs:[0x100] */
    static const uint8_t moffs64_fs[] = {0x64, 0x67, 0xA1, 0x00, 0x01, 0x00, 0x00};
    /* 64-bit: 67 F3 A4  rep movsb (ECX/ESI/EDI) */
    static const uint8_t rep_movsb64[] = {0x67, 0xF3, 0xA4};
    /* 64-bit: 67 D7  xlatb ([EBX + AL]) */
    static const uint8_t xlat64[] = {0x67, 0xD7};
    /* 64-bit: 67 E2 02  loop +2 (ECX, zero-extends to RCX) */
    static const uint8_t loop64[] = {0x67, 0xE2, 0x02};
    /* 64-bit: 67 E3 04  jecxz +4 (tests ECX, ignores upper 32 bits of RCX) */
    static const uint8_t jecxz64[] = {0x67, 0xE3, 0x04};
    /* 32-bit: 67 E2 02  loop +2 (CX, preserves upper 16 bits of ECX) */
    static const uint8_t loop32[] = {0x67, 0xE2, 0x02};
    /* 32-bit: 67 E3 04  jcxz +4 (tests CX, ignores upper 16 bits of ECX) */
    static const uint8_t jcxz32[] = {0x67, 0xE3, 0x04};

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, moffs64, sizeof moffs64);
    put_le64_p17(g_mem, 0x2000, 0x0000000012345678ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000000012345678ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, moffs64_fs, sizeof moffs64_fs);
    g_cpu.fs_base = 0x2000;
    put_le64_p17(g_mem, 0x2100, 0x00000000AABBCCDDULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x00000000AABBCCDDULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, rep_movsb64, sizeof rep_movsb64);
    g_cpu.gpr[EXEC_SI] = 0xFFFFFFFF00002000ULL;
    g_cpu.gpr[EXEC_DI] = 0xFFFFFFFF00002100ULL;
    g_cpu.gpr[EXEC_CX] = 0xFFFFFFFF00000003ULL;
    g_mem[0x2000] = 'T';
    g_mem[0x2001] = 'A';
    g_mem[0x2002] = 'T';
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_mem[0x2100] == 'T' && g_mem[0x2101] == 'A' && g_mem[0x2102] == 'T');
    CHECK(g_cpu.gpr[EXEC_SI] == 0x0000000000002003ULL);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x0000000000002103ULL);
    CHECK(g_cpu.gpr[EXEC_CX] == 0ULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, xlat64, sizeof xlat64);
    g_cpu.gpr[EXEC_BX] = 0xFFFFFFFF00002000ULL;
    g_cpu.gpr[EXEC_AX] = 0x02;
    g_mem[0x2002] = 0x7E;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.gpr[EXEC_AX] & 0xFF) == 0x7E);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, loop64, sizeof loop64);
    g_cpu.gpr[EXEC_CX] = 0xFFFFFFFF00000002ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_CX] == 1ULL);
    CHECK(g_cpu.ip == 0x105);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, jecxz64, sizeof jecxz64);
    g_cpu.gpr[EXEC_CX] = 0xFFFFFFFF00000000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x107);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, loop32, sizeof loop32);
    g_cpu.gpr[EXEC_CX] = 0xABCD0002ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_CX] == 0xABCD0001ULL);
    CHECK(g_cpu.ip == 0x105);

    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, jcxz32, sizeof jcxz32);
    g_cpu.gpr[EXEC_CX] = 0xABCD0000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x107);
}

static void phase18_addr67_cpu_gate(void) {
    /* ADR-0318 D4: 16-bit 0x67 requires CPU_FEAT_I386 via raise_ud. */
    static const uint8_t code[] = {0x67, 0x8B, 0x03};
    const CpuDef *i286 = cpu_isa_lookup("i286");
    const CpuDef *i386 = cpu_isa_lookup("i386");
    CHECK(i286 != NULL && i386 != NULL);

    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.profile = i286;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);

    /* Segmented 16-bit delivers vector 6 (#UD) when profile lacks i386. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.profile = i286;
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    g_mem[6 * 4 + 0] = 0x50;
    g_mem[6 * 4 + 1] = 0x05;
    g_mem[6 * 4 + 2] = 0x00;
    g_mem[6 * 4 + 3] = 0x00;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0550);

    /* Succeeds on i386. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.profile = i386;
    g_cpu.gpr[EXEC_BX] = 0x2000;
    g_mem[0x2000] = 0x78;
    g_mem[0x2001] = 0x56;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x5678ULL);
}

static void phase19_far_direct(void) {
    /* ADR-0319 D2: 9A (CALL ptr16:16) and EA (JMP ptr16:16) in segmented 16-bit. */
    static const uint8_t call_far[] = {0x9A, 0x10, 0x00, 0x00, 0x10};
    static const uint8_t jmp_far[] = {0xEA, 0x20, 0x00, 0x00, 0x10};
    static const uint8_t trunc[] = {0x9A, 0x10, 0x00};
    static uint8_t seg_mem[0x20000];
    uint16_t orig_flags;

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, call_far, sizeof call_far);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0x0000;
    g_cpu.seg[3] = 0x0000;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    g_cpu.flags = (1u << EXEC_F_CF) | (1u << EXEC_F_ZF);
    orig_flags = (uint16_t)g_cpu.flags;
    /* Place NOP at 0x1000:0x0010 (linear 0x10010). */
    seg_mem[0x10010] = 0x90;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg[0] == 0x1000);
    CHECK(g_cpu.ip == 0x0010);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FFC);
    CHECK(seg_mem[0x3FFC] == 0x05 && seg_mem[0x3FFD] == 0x01); /* return IP = 0x0105 */
    CHECK(seg_mem[0x3FFE] == 0x00 && seg_mem[0x3FFF] == 0x00); /* old CS = 0x0000 */
    CHECK(g_cpu.flags == orig_flags);

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, jmp_far, sizeof jmp_far);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0x0000;
    g_cpu.flags = orig_flags;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg[0] == 0x1000);
    CHECK(g_cpu.ip == 0x0020);
    CHECK(g_cpu.flags == orig_flags);

    /* Truncation rollback */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, trunc, sizeof trunc);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0x0000;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
    CHECK(g_cpu.seg[0] == 0x0000);
    CHECK(g_cpu.ip == 0x0100);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x4000);
}

static void phase19_far_indirect(void) {
    /* ADR-0319 D3: FF /3 (CALL m16:16) and FF /5 (JMP m16:16). */
    static const uint8_t call_m[] = {0xFF, 0x1F};         /* call far [bx] */
    static const uint8_t jmp_m_es[] = {0x26, 0xFF, 0x2F}; /* jmp far es:[bx] */
    static const uint8_t jmp_a32[] = {0x67, 0xFF, 0x2B};  /* jmp far [ebx] */
    static const uint8_t call_reg[] = {0xFF, 0xD8};       /* FF /3 mod=3 */
    static const uint8_t lock_call[] = {0xF0, 0xFF, 0x1F};
    static uint8_t seg_mem[0x20000];

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, call_m, sizeof call_m);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0x0000;
    g_cpu.seg[1] = 0x0200;
    g_cpu.seg[3] = 0x0000;
    g_cpu.gpr[EXEC_BX] = 0x0010;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    /* Far ptr at DS:0010 = 0x2010: 0x0034, 0x1000 */
    seg_mem[0x2010] = 0x34;
    seg_mem[0x2011] = 0x00;
    seg_mem[0x2012] = 0x00;
    seg_mem[0x2013] = 0x10;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg[0] == 0x1000);
    CHECK(g_cpu.ip == 0x0034);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x3FFC);
    CHECK(seg_mem[0x3FFC] == 0x02 && seg_mem[0x3FFD] == 0x01); /* ret IP = 0x0102 */

    /* ES: override */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, jmp_m_es, sizeof jmp_m_es);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0300;
    g_cpu.gpr[EXEC_BX] = 0x0020;
    seg_mem[0x3020] = 0x78;
    seg_mem[0x3021] = 0x56;
    seg_mem[0x3022] = 0x00;
    seg_mem[0x3023] = 0x08;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg[0] == 0x0800);
    CHECK(g_cpu.ip == 0x5678);

    /* 0x67 64 KiB segment limit check */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, jmp_a32, sizeof jmp_a32);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_BX] = 0xFFFDULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);

    /* Register operand and LOCK rejected */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, call_reg, sizeof call_reg);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lock_call, sizeof lock_call);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase19_far_ret(void) {
    /* ADR-0319 D4: CB (RETF) and CA iw (RETF imm16). */
    static const uint8_t retf[] = {0xCB};
    static const uint8_t retf4[] = {0xCA, 0x04, 0x00};
    static uint8_t seg_mem[0x20000];

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, retf, sizeof retf);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x3FFC;
    seg_mem[0x3FFC] = 0x05;
    seg_mem[0x3FFD] = 0x01;
    seg_mem[0x3FFE] = 0x00;
    seg_mem[0x3FFF] = 0x02;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0105);
    CHECK(g_cpu.seg[0] == 0x0200);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x4000);

    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, retf4, sizeof retf4);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x3FF8;
    seg_mem[0x3FF8] = 0x22;
    seg_mem[0x3FF9] = 0x00;
    seg_mem[0x3FFA] = 0x00;
    seg_mem[0x3FFB] = 0x05;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0022);
    CHECK(g_cpu.seg[0] == 0x0500);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x4000);
}

static void phase19_far_rejections(void) {
    /* ADR-0319 D1: reject all six far opcodes in flat 16, 32, and 64-bit modes. */
    static const uint8_t cases[][5] = {
        {0x9A, 0x10, 0x00, 0x00, 0x10},
        {0xEA, 0x10, 0x00, 0x00, 0x10},
        {0xFF, 0x1B},
        {0xFF, 0x2B},
        {0xCB},
        {0xCA, 0x04, 0x00},
    };
    static const int modes[3] = {16, 32, 64};
    size_t m, i;
    for (m = 0; m < 3; m++) {
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            setup_flat_mem(modes[m], 0x100, g_mem, EXEC_MEM_SIZE, cases[i], 5);
            g_cpu.gpr[EXEC_SP] = 0x4000;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
        }
    }
}

static void phase20_lds_les(void) {
    /* ADR-0320 D1: C5 (LDS r16, m16:16) and C4 (LES r16, m16:16) in segmented 16-bit mode. */
    static const uint8_t lds_si_bx[] = {0xC5, 0x37};          /* lds si, [bx] */
    static const uint8_t les_di_bx_es[] = {0x26, 0xC4, 0x3F}; /* les di, [es:bx] */
    static const uint8_t les_a32[] = {0x67, 0xC4, 0x3B};      /* a32 les di, [ebx] */
    static const uint8_t les_reg[] = {0xC4, 0xC3};            /* mod == 3 rejected */
    static const uint8_t lds_reg[] = {0xC5, 0xC3};            /* mod == 3 rejected */
    static const uint8_t lds_lock[] = {0xF0, 0xC5, 0x37};     /* LOCK rejected */
    static const uint8_t lds_op66[] = {0x66, 0xC5, 0x37};     /* 0x66 rejected */
    static const uint8_t vex_andn32[] = {0xC4, 0xE2, 0x70, 0xF2, 0xC2};
    static uint8_t seg_mem[0x40000];

    /* LDS SI, [BX] from DS:0x0010 = 0x2000:0x1234 */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lds_si_bx, sizeof lds_si_bx);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0200; /* DS */
    g_cpu.gpr[EXEC_BX] = 0x0010;
    g_cpu.flags = 0x0341;
    seg_mem[0x2010] = 0x34;
    seg_mem[0x2011] = 0x12;
    seg_mem[0x2012] = 0x00;
    seg_mem[0x2013] = 0x20;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SI] == 0x1234);
    CHECK(g_cpu.seg[1] == 0x2000);
    CHECK(g_cpu.flags == 0x0341);
    CHECK(g_cpu.ip == 0x0102);

    /* LES DI, [ES:BX] from ES:0x0020 = 0x3000:0x5678 */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, les_di_bx_es, sizeof les_di_bx_es);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0300; /* ES */
    g_cpu.gpr[EXEC_BX] = 0x0020;
    seg_mem[0x3020] = 0x78;
    seg_mem[0x3021] = 0x56;
    seg_mem[0x3022] = 0x00;
    seg_mem[0x3023] = 0x30;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x5678);
    CHECK(g_cpu.seg[2] == 0x3000);
    CHECK(g_cpu.ip == 0x0103);

    /* 0x67 64 KiB segment-limit check */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, les_a32, sizeof les_a32);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_BX] = 0xFFFDULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);

    /* Rejections: mod==3, LOCK, 0x66, flat 16-bit C4/C5, 32/64-bit C5 */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, les_reg, sizeof les_reg);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lds_reg, sizeof lds_reg);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lds_lock, sizeof lds_lock);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lds_op66, sizeof lds_op66);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, lds_si_bx, sizeof lds_si_bx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, les_di_bx_es + 1, 2);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lds_si_bx, sizeof lds_si_bx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lds_si_bx, sizeof lds_si_bx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* 32-bit 0xC4 still routes to VEX3 BMI1 decoder */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, vex_andn32, sizeof vex_andn32);
    g_cpu.gpr[EXEC_CX] = 0x00000F0FULL;
    g_cpu.gpr[EXEC_DX] = 0x0000FFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000F0F0ULL);
}

static uint32_t p20_seq_in(void *user, uint16_t port, int width) {
    PortLog *p = (PortLog *)user;
    uint32_t v = p->in_return + (uint32_t)p->in_calls;
    p->in_calls++;
    p->in_port = port;
    p->in_width = width;
    return v;
}

static void p20_seq_out(void *user, uint16_t port, int width, uint32_t value) {
    PortLog *p = (PortLog *)user;
    p->out_calls++;
    p->out_port = port;
    p->out_width = width;
    p->out_value = value;
}

static void phase20_ins_outs(void) {
    /* ADR-0320 D2: 6C..6F (INSB/INSW/INSD/OUTSB/OUTSW/OUTSD). */
    static const uint8_t rep_insb[] = {0xF3, 0x6C};
    static const uint8_t insw[] = {0x6D};
    static const uint8_t rep_outsb[] = {0xF3, 0x6E};
    static const uint8_t outsw_es[] = {0x26, 0x6F};
    static const uint8_t insd[] = {0x6D};
    static uint8_t seg_mem[0x40000];
    PortLog log;

    /* REP INSB in segmented 16-bit mode (DF=0, CX=3) */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, rep_insb, sizeof rep_insb);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0200; /* ES */
    g_cpu.gpr[EXEC_DI] = 0x0010;
    g_cpu.gpr[EXEC_CX] = 3;
    g_cpu.gpr[EXEC_DX] = 0x03F8;
    memset(&log, 0, sizeof log);
    log.in_return = 0x41;
    exec_set_port_cb(&g_cpu, p20_seq_in, p20_seq_out, &log);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(log.in_calls == 3 && log.in_port == 0x03F8 && log.in_width == 1);
    CHECK(seg_mem[0x2010] == 0x41 && seg_mem[0x2011] == 0x42 && seg_mem[0x2012] == 0x43);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x0013 && g_cpu.gpr[EXEC_CX] == 0);
    CHECK(g_cpu.cycle_count == 1 + 3 + 3); /* 1 + 3 data bytes + 3 port accesses */

    /* REP INSB with CX=0 is a no-op even with NULL port callback */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, rep_insb, sizeof rep_insb);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_CX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.cycle_count == 1);

    /* INSW with DF=1 decrements DI by 2 */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, insw, sizeof insw);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0200;
    g_cpu.gpr[EXEC_DI] = 0x0020;
    g_cpu.gpr[EXEC_DX] = 0x01F0;
    g_cpu.flags = 1u << EXEC_F_DF;
    memset(&log, 0, sizeof log);
    log.in_return = 0xBEEF;
    exec_set_port_cb(&g_cpu, p20_seq_in, p20_seq_out, &log);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(log.in_calls == 1 && log.in_width == 2);
    CHECK(seg_mem[0x2020] == 0xEF && seg_mem[0x2021] == 0xBE);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x001E);

    /* REP OUTSB with DF=0, CX=2 */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, rep_outsb, sizeof rep_outsb);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0100; /* DS */
    g_cpu.gpr[EXEC_SI] = 0x0030;
    g_cpu.gpr[EXEC_CX] = 2;
    g_cpu.gpr[EXEC_DX] = 0x0080;
    seg_mem[0x1030] = 0x55;
    seg_mem[0x1031] = 0xAA;
    memset(&log, 0, sizeof log);
    exec_set_port_cb(&g_cpu, p20_seq_in, p20_seq_out, &log);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(log.out_calls == 2 && log.out_port == 0x0080 && log.out_width == 1);
    CHECK(log.out_value == 0xAA);
    CHECK(g_cpu.gpr[EXEC_SI] == 0x0032 && g_cpu.gpr[EXEC_CX] == 0);

    /* OUTSW with ES: override */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, outsw_es, sizeof outsw_es);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0300;
    g_cpu.gpr[EXEC_SI] = 0x0004;
    g_cpu.gpr[EXEC_DX] = 0x0040;
    seg_mem[0x3004] = 0x34;
    seg_mem[0x3005] = 0x12;
    memset(&log, 0, sizeof log);
    exec_set_port_cb(&g_cpu, p20_seq_in, p20_seq_out, &log);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(log.out_calls == 1 && log.out_width == 2 && log.out_value == 0x1234);
    CHECK(g_cpu.gpr[EXEC_SI] == 0x0006);

    /* 32-bit INSD width = 4 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, insd, sizeof insd);
    g_cpu.gpr[EXEC_DI] = 0x2000;
    g_cpu.gpr[EXEC_DX] = 0x0CF8;
    memset(&log, 0, sizeof log);
    log.in_return = 0x12345678u;
    exec_set_port_cb(&g_cpu, p20_seq_in, p20_seq_out, &log);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(log.in_calls == 1 && log.in_width == 4);
    CHECK(g_mem[0x2000] == 0x78 && g_mem[0x2003] == 0x12);
    CHECK(g_cpu.gpr[EXEC_DI] == 0x2004);

    /* Missing callback rejects with EXEC_ERR_UNSUPPORTED */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, insw, sizeof insw);
    g_cpu.gpr[EXEC_DI] = 0x2000;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* CPU gating: 8086 rejects INS with EXEC_ERR_UD; 186 accepts */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, insw, sizeof insw);
    g_cpu.profile = cpu_lookup("8086");
    g_cpu.gpr[EXEC_DI] = 0x2000;
    memset(&log, 0, sizeof log);
    exec_set_port_cb(&g_cpu, p20_seq_in, p20_seq_out, &log);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(log.in_calls == 0);
}

static void phase21_daa_das(void) {
    /* ADR-0321 D2: DAA (0x27) and DAS (0x2F) per Intel SDM Vol. 2. */
    static const uint8_t daa[] = {0x27};
    static const uint8_t das[] = {0x2F};

    /* DAA: 0x6C (low nibble > 9, <= 0x99) -> 0x72, AF=1, CF=0 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, daa, sizeof daa);
    g_cpu.gpr[EXEC_AX] = 0x126C;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1272);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);

    /* DAA: 0xA0 (old_al > 0x99, low nibble 0) -> 0x00, AF=0, CF=1, ZF=1 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, daa, sizeof daa);
    g_cpu.gpr[EXEC_AX] = 0xAABBCCA0u;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xAABBCC00u);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 1);

    /* DAA with AF=1 and CF=1: 0x32 -> 0x98, AF=1, CF=1, SF=1 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, daa, sizeof daa);
    g_cpu.gpr[EXEC_AX] = 0x0032;
    g_cpu.flags = (1u << EXEC_F_AF) | (1u << EXEC_F_CF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0098);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 1);

    /* DAS: 0x05 - 0x09 = 0xFC -> DAS -> 0x96, AF=1, CF=1 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, das, sizeof das);
    g_cpu.gpr[EXEC_AX] = 0x00FC;
    g_cpu.flags = (1u << EXEC_F_AF) | (1u << EXEC_F_CF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0096);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    /* DAS: 0x1A -> 0x14, AF=1, CF=0 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, das, sizeof das);
    g_cpu.gpr[EXEC_AX] = 0x001A;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0014);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);
}

static void phase21_aaa_aas(void) {
    /* ADR-0321 D3: AAA (0x37) and AAS (0x3F) per Intel SDM Vol. 2. */
    static const uint8_t aaa[] = {0x37};
    static const uint8_t aas[] = {0x3F};

    /* AAA adjust branch: AX=0x090E -> 0x0A04, AF=CF=1 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, aaa, sizeof aaa);
    g_cpu.gpr[EXEC_AX] = 0x090E;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0A04);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    /* AAA non-adjust branch: AX=0x0335 -> 0x0305, AF=CF=0 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, aaa, sizeof aaa);
    g_cpu.gpr[EXEC_AX] = 0x0335;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0305);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    /* AAS adjust branch: AX=0x02FC (AF=1) -> 0x0106, AF=CF=1 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, aas, sizeof aas);
    g_cpu.gpr[EXEC_AX] = 0xDEAD02FCu;
    g_cpu.flags = (1u << EXEC_F_AF);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xDEAD0106u);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    /* AAS non-adjust branch: AX=0x0237 -> 0x0207, AF=CF=0 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, aas, sizeof aas);
    g_cpu.gpr[EXEC_AX] = 0x0237;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0207);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);
}

static void phase21_aam_aad(void) {
    /* ADR-0321 D4: AAM imm8 (0xD4 ib) and AAD imm8 (0xD5 ib). */
    static const uint8_t aam10[] = {0xD4, 0x0A};
    static const uint8_t aam8[] = {0xD4, 0x08};
    static const uint8_t aam0[] = {0xD4, 0x00};
    static const uint8_t aad10[] = {0xD5, 0x0A};
    static const uint8_t aad16[] = {0xD5, 0x10};
    static const uint8_t trunc_aam[] = {0xD4};
    static uint8_t seg_mem[0x20000];

    /* AAM 10: AL=47 (0x2F) -> AH=4, AL=7 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, aam10, sizeof aam10);
    g_cpu.gpr[EXEC_AX] = 0x002F;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0407);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 0);

    /* AAM 8: AL=0x18 (24) -> AH=3, AL=0, ZF=1, PF=1 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, aam8, sizeof aam8);
    g_cpu.gpr[EXEC_AX] = 0x55550018u;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x55550300u);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 1);

    /* AAM 0: flat -> EXEC_ERR_DIVIDE rollback; segmented 16-bit -> IVT vector 0 fault */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, aam0, sizeof aam0);
    g_cpu.gpr[EXEC_AX] = 0x0042;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_DIVIDE);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0042 && g_cpu.ip == 0x100);

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, aam0, sizeof aam0);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x4000;
    seg_mem[0x0000] = 0x34;
    seg_mem[0x0001] = 0x12;
    seg_mem[0x0002] = 0x00;
    seg_mem[0x0003] = 0x10;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.seg[0] == 0x1000 && g_cpu.ip == 0x1234);

    /* AAD 10: AX=0x0407 -> AX=0x002F (47) */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, aad10, sizeof aad10);
    g_cpu.gpr[EXEC_AX] = 0x0407;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x002F);

    /* AAD 16: AX=0x0A05 -> AX=0x00A5, SF=1 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, aad16, sizeof aad16);
    g_cpu.gpr[EXEC_AX] = 0xCAFE0A05u;
    g_cpu.flags = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xCAFE00A5u);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 1);

    /* Truncation rollback */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, trunc_aam, sizeof trunc_aam);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRUNCATED);
}

static void phase21_bcd_rejections(void) {
    /* ADR-0321 D1: all six opcodes rejected in 64-bit mode. */
    static const uint8_t cases[][2] = {
        {0x27}, {0x2F}, {0x37}, {0x3F}, {0xD4, 0x0A}, {0xD5, 0x0A},
    };
    size_t i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, cases[i], 2);
        CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    }
}

typedef struct {
    int calls;
    int kind;
    int vector;
    int ret;
} P22TrapLog;

static int p22_trap_cb(void *user, int kind, int vector) {
    P22TrapLog *log = (P22TrapLog *)user;
    log->calls++;
    log->kind = kind;
    log->vector = vector;
    return log->ret;
}

static void phase22_group1_82(void) {
    /* ADR-0322 D1: 0x82 is a 16/32-bit group-1 r/m8, imm8 alias for 0x80. */
    static const uint8_t add_al[] = {0x82, 0xC0, 0x05};         /* add al, 5 */
    static const uint8_t sub_al[] = {0x82, 0xE8, 0x03};         /* sub al, 3 */
    static const uint8_t cmp_al[] = {0x82, 0xF8, 0x0A};         /* cmp al, 10 */
    static const uint8_t lock_add[] = {0xF0, 0x82, 0x07, 0x04}; /* lock add [bx], 4 */

    /* 16-bit add */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, add_al, sizeof add_al);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1239);
    CHECK(g_cpu.ip == 0x103);

    /* 32-bit sub */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, sub_al, sizeof sub_al);
    g_cpu.gpr[EXEC_AX] = 0xABCDEF05u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xABCDEF02u);

    /* 16-bit cmp sets ZF */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, cmp_al, sizeof cmp_al);
    g_cpu.gpr[EXEC_AX] = 0x000A;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x000A);

    /* LOCK memory form allowed on /0 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, lock_add, sizeof lock_add);
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_mem[0x0200] = 0x10;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_mem[0x0200] == 0x14);

    /* 64-bit mode rejected */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, add_al, sizeof add_al);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(g_cpu.ip == 0x100);
}

static void phase22_bound(void) {
    /* ADR-0322 D2: BOUND r16/r32, m (0x62), i80186-gated, 16/32-bit only. */
    static const uint8_t bound16[] = {0x62, 0x07};   /* bound ax, [bx] */
    static const uint8_t bound32[] = {0x62, 0x03};   /* bound eax, [ebx] */
    static const uint8_t bound_reg[] = {0x62, 0xC3}; /* invalid mod=3 */
    static const uint8_t lock_bound[] = {0xF0, 0x62, 0x07};
    static const uint8_t rep_bound[] = {0xF3, 0x62, 0x07};
    uint8_t seg_mem[0x20000];
    const CpuDef *c8086 = cpu_lookup("8086");
    const CpuDef *c186 = cpu_lookup("80186");

    /* 16-bit in-range (signed: -5 .. +10, ax = -5) */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, bound16, sizeof bound16);
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_mem[0x0200] = 0xFB;
    g_mem[0x0201] = 0xFF; /* -5 */
    g_mem[0x0202] = 0x0A;
    g_mem[0x0203] = 0x00; /* +10 */
    g_cpu.gpr[EXEC_AX] = 0xFFFB;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x102);

    /* 16-bit flat out-of-bounds -> EXEC_ERR_UNSUPPORTED, IP unchanged */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, bound16, sizeof bound16);
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_mem[0x0200] = 0x00;
    g_mem[0x0201] = 0x00; /* 0 */
    g_mem[0x0202] = 0x0A;
    g_mem[0x0203] = 0x00;        /* 10 */
    g_cpu.gpr[EXEC_AX] = 0x000B; /* 11 > 10 */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(g_cpu.ip == 0x100);

    /* 16-bit segmented out-of-bounds -> #BR IVT vector 5 */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, bound16, sizeof bound16);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0x0000;
    g_cpu.seg[1] = 0x0000;
    g_cpu.seg[3] = 0x0000;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    g_cpu.gpr[EXEC_BX] = 0x0200;
    seg_mem[0x0200] = 0x00;
    seg_mem[0x0201] = 0x00; /* 0 */
    seg_mem[0x0202] = 0x05;
    seg_mem[0x0203] = 0x00; /* 5 */
    seg_mem[5 * 4 + 0] = 0x34;
    seg_mem[5 * 4 + 1] = 0x12; /* IP=0x1234 */
    seg_mem[5 * 4 + 2] = 0x00;
    seg_mem[5 * 4 + 3] = 0x04;   /* CS=0x0400 */
    g_cpu.gpr[EXEC_AX] = 0xFFFF; /* -1 < 0 */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x1234 && g_cpu.seg[0] == 0x0400);

    /* 32-bit in-range */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bound32, sizeof bound32);
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_mem[0x0200] = 0xF6;
    g_mem[0x0201] = 0xFF;
    g_mem[0x0202] = 0xFF;
    g_mem[0x0203] = 0xFF; /* -10 */
    g_mem[0x0204] = 0x64;
    g_mem[0x0205] = 0x00;
    g_mem[0x0206] = 0x00;
    g_mem[0x0207] = 0x00; /* +100 */
    g_cpu.gpr[EXEC_AX] = 0x00000064u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* i80186 gate */
    CHECK(c8086 != NULL && c186 != NULL);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, bound16, sizeof bound16);
    g_cpu.profile = c8086;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    g_cpu.profile = c186;
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_mem[0x0200] = 0;
    g_mem[0x0201] = 0;
    g_mem[0x0202] = 10;
    g_mem[0x0203] = 0;
    g_cpu.gpr[EXEC_AX] = 5;
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* Rejections: 64-bit, mod=3, LOCK, REP */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, bound16, sizeof bound16);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, bound_reg, sizeof bound_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, lock_bound, sizeof lock_bound);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, rep_bound, sizeof rep_bound);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase22_int1(void) {
    /* ADR-0322 D3: 0xF1 (INT1/ICEBP) via int_deliver(c, 1, &ip). */
    static const uint8_t int1[] = {0xF1};
    static const uint8_t lock_int1[] = {0xF0, 0xF1};
    static const uint8_t rep_int1[] = {0xF3, 0xF1};
    uint8_t seg_mem[0x20000];
    P22TrapLog tlog;

    /* Trap hook handled in 64-bit mode */
    memset(&tlog, 0, sizeof tlog);
    tlog.ret = 1;
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, int1, sizeof int1);
    exec_set_trap_cb(&g_cpu, p22_trap_cb, &tlog);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(tlog.calls == 1 && tlog.kind == EXEC_TRAP_INT && tlog.vector == 1);
    CHECK(g_cpu.ip == 0x101);

    /* Segmented 16-bit IVT vector 1 delivery */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, int1, sizeof int1);
    g_cpu.segmented = true;
    g_cpu.seg[0] = 0x0000;
    g_cpu.seg[3] = 0x0000;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    seg_mem[1 * 4 + 0] = 0x78;
    seg_mem[1 * 4 + 1] = 0x56; /* IP=0x5678 */
    seg_mem[1 * 4 + 2] = 0x00;
    seg_mem[1 * 4 + 3] = 0x02; /* CS=0x0200 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x5678 && g_cpu.seg[0] == 0x0200);

    /* Flat mode without hook rejected */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, int1, sizeof int1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);

    /* LOCK / REP rejected */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, lock_int1, sizeof lock_int1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, rep_int1, sizeof rep_int1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase22_lss(void) {
    /* ADR-0322 D4: 0x0F B2 (LSS r16, m16:16), segmented 16-bit real mode, i386-gated. */
    static const uint8_t lss_sp[] = {0x0F, 0xB2, 0x27};       /* lss sp, [bx] */
    static const uint8_t lss_es[] = {0x26, 0x0F, 0xB2, 0x27}; /* lss sp, [es:bx] */
    static const uint8_t lss_reg[] = {0x0F, 0xB2, 0xE0};      /* mod=3 invalid */
    static const uint8_t lss_66[] = {0x66, 0x0F, 0xB2, 0x27};
    uint8_t seg_mem[0x20000];
    const CpuDef *c286 = cpu_lookup("286");
    const CpuDef *c386 = cpu_lookup("386dx");

    /* Segmented 16-bit LSS SP, [DS:BX] */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lss_sp, sizeof lss_sp);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0100; /* DS */
    g_cpu.gpr[EXEC_BX] = 0x0010;
    seg_mem[0x1010] = 0x00;
    seg_mem[0x1011] = 0x08; /* SP=0x0800 */
    seg_mem[0x1012] = 0x00;
    seg_mem[0x1013] = 0x03; /* SS=0x0300 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x0800 && g_cpu.seg[3] == 0x0300);

    /* ES: override */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lss_es, sizeof lss_es);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0200; /* ES */
    g_cpu.gpr[EXEC_BX] = 0x0020;
    seg_mem[0x2020] = 0xFE;
    seg_mem[0x2021] = 0x0F; /* SP=0x0FFE */
    seg_mem[0x2022] = 0x00;
    seg_mem[0x2023] = 0x05; /* SS=0x0500 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x0FFE && g_cpu.seg[3] == 0x0500);

    /* i386 gate (segmented 16-bit delivers #UD via IVT vector 6 -> EXEC_ERR_FAULT) */
    CHECK(c286 != NULL && c386 != NULL);
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lss_sp, sizeof lss_sp);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    g_cpu.profile = c286;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lss_sp, sizeof lss_sp);
    g_cpu.segmented = true;
    g_cpu.profile = c386;
    g_cpu.seg[1] = 0x0100;
    g_cpu.gpr[EXEC_BX] = 0x0010;
    seg_mem[0x1010] = 0x34;
    seg_mem[0x1011] = 0x12;
    seg_mem[0x1012] = 0x78;
    seg_mem[0x1013] = 0x56;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x1234 && g_cpu.seg[3] == 0x5678);

    /* Rejections: flat 16, 32, 64, mod=3, 0x66 */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, lss_sp, sizeof lss_sp);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lss_sp, sizeof lss_sp);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lss_sp, sizeof lss_sp);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lss_reg, sizeof lss_reg);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lss_66, sizeof lss_66);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase23_jcc_rel16(void) {
    /* ADR-0323 D1: near Jcc rel16 (0F 80..8F) in 16-bit mode and 66-prefixed 32-bit mode. */
    static const uint8_t jz_fwd[] = {0x0F, 0x84, 0x10, 0x00};  /* jz +0x10 */
    static const uint8_t jz_back[] = {0x0F, 0x84, 0xF0, 0xFF}; /* jz -0x10 */
    static const uint8_t o16_jz_32[] = {0x66, 0x0F, 0x84, 0x04, 0x00};
    static const uint8_t jz_64_r32[] = {0x66, 0x0F, 0x84, 0x04, 0x00, 0x00, 0x00};
    const CpuDef *c8086 = cpu_lookup("8086");
    const CpuDef *c386 = cpu_lookup("386dx");
    CHECK(c8086 != NULL && c386 != NULL);

    /* 16-bit taken forward */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, jz_fwd, sizeof jz_fwd);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x114);

    /* 16-bit not taken */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, jz_fwd, sizeof jz_fwd);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 0);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x104);

    /* 16-bit taken backward */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, jz_back, sizeof jz_back);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0F4);

    /* 16-bit i8086 -> EXEC_ERR_UD; i386 -> OK */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, jz_fwd, sizeof jz_fwd);
    g_cpu.profile = c8086;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(g_cpu.ip == 0x100);
    g_cpu.profile = c386;
    exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x114);

    /* 32-bit with 0x66 prefix: fetches rel16 and masks target IP to 0xFFFF */
    {
        uint8_t mem32[0x20000];
        memset(mem32, 0, sizeof mem32);
        setup_flat_mem(32, 0x10100, mem32, sizeof mem32, o16_jz_32, sizeof o16_jz_32);
        exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
        CHECK(exec_step(&g_cpu) == EXEC_OK);
        CHECK(g_cpu.ip == 0x0109);
    }

    /* 64-bit ignores 0x66 and fetches rel32 */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, jz_64_r32, sizeof jz_64_r32);
    exec_flag_set(&g_cpu, EXEC_F_ZF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x10B);
}

static void phase23_movnti(void) {
    /* ADR-0323 D2: MOVNTI m32/m64, r32/r64 (0F C3), sse2-gated, memory-only. */
    static const uint8_t movnti32[] = {0x0F, 0xC3, 0x03};        /* movnti [ebx], eax */
    static const uint8_t movnti64[] = {0x48, 0x0F, 0xC3, 0x07};  /* movnti [rdi], rax */
    static const uint8_t movnti16[] = {0x0F, 0xC3, 0x07};        /* movnti [bx], eax */
    static const uint8_t movnti_reg[] = {0x0F, 0xC3, 0xC3};      /* mod=3 invalid */
    static const uint8_t movnti_66[] = {0x66, 0x0F, 0xC3, 0x03}; /* mandatory prefix conflict */
    static const uint8_t movnti_lock[] = {0xF0, 0x0F, 0xC3, 0x03};
    static const uint8_t movnti_rep[] = {0xF3, 0x0F, 0xC3, 0x03};
    const CpuDef *c486 = cpu_lookup("486dx");
    const CpuDef *csse2 = cpu_lookup("pentium4");
    CHECK(c486 != NULL && csse2 != NULL);
    uint8_t seg_mem[0x20000];

    /* 32-bit store */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movnti32, sizeof movnti32);
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_cpu.gpr[EXEC_AX] = 0xDEADBEEFu;
    g_cpu.flags = 0x0045;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x103);
    CHECK(g_cpu.flags == 0x0045);
    CHECK(g_mem[0x0200] == 0xEF && g_mem[0x0201] == 0xBE && g_mem[0x0202] == 0xAD &&
          g_mem[0x0203] == 0xDE);

    /* 64-bit store */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, movnti64, sizeof movnti64);
    g_cpu.gpr[EXEC_DI] = 0x0200;
    g_cpu.gpr[EXEC_AX] = 0x0102030405060708ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_mem[0x0200] == 0x08 && g_mem[0x0207] == 0x01);

    /* Segmented 16-bit store (m32, r32) */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, movnti16, sizeof movnti16);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0100; /* DS = 0x0100 -> linear 0x1000 */
    g_cpu.gpr[EXEC_BX] = 0x0020;
    g_cpu.gpr[EXEC_AX] = 0x11223344u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(seg_mem[0x1020] == 0x44 && seg_mem[0x1023] == 0x11);

    /* Profile gate: i486 -> #UD, pentium4 (sse2) -> OK */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movnti32, sizeof movnti32);
    g_cpu.profile = c486;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    g_cpu.profile = csse2;
    g_cpu.gpr[EXEC_BX] = 0x0200;
    g_cpu.gpr[EXEC_AX] = 0xCAFEBABEu;
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* Rejections */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movnti_reg, sizeof movnti_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movnti_66, sizeof movnti_66);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movnti_lock, sizeof movnti_lock);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, movnti_rep, sizeof movnti_rep);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase23_ud0_ud1(void) {
    /* ADR-0323 D3: UD1 (0F B9) and UD0 (0F FF) via raise_ud. */
    static const uint8_t ud1[] = {0x0F, 0xB9};
    static const uint8_t ud0[] = {0x0F, 0xFF};
    static const uint8_t lock_ud1[] = {0xF0, 0x0F, 0xB9};
    static const uint8_t rep_ud0[] = {0xF3, 0x0F, 0xFF};
    uint8_t seg_mem[0x20000];

    /* Flat 32-bit UD1/UD0 -> EXEC_ERR_UD, IP unchanged */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, ud1, sizeof ud1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(g_cpu.ip == 0x100);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, ud0, sizeof ud0);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(g_cpu.ip == 0x100);

    /* Segmented 16-bit UD1 -> IVT vector 6 frame pushing snap_ip */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, ud1, sizeof ud1);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    seg_mem[6 * 4] = 0x00;
    seg_mem[6 * 4 + 1] = 0x04; /* IP = 0x0400 */
    seg_mem[6 * 4 + 2] = 0x00;
    seg_mem[6 * 4 + 3] = 0x00; /* CS = 0x0000 */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0400);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x04FA);
    CHECK(seg_mem[0x04FA] == 0x00 && seg_mem[0x04FB] == 0x01); /* pushed snap_ip 0x0100 */

    /* Segmented 16-bit UD0 -> IVT vector 6 frame pushing snap_ip */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, ud0, sizeof ud0);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    seg_mem[6 * 4] = 0x34;
    seg_mem[6 * 4 + 1] = 0x12; /* IP = 0x1234 */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x1234);

    /* Rejections */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lock_ud1, sizeof lock_ud1);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, rep_ud0, sizeof rep_ud0);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void put_desc(uint8_t *mem, uint64_t addr, uint32_t base, uint32_t limit, uint8_t access,
                     uint8_t flags_hi) {
    mem[addr + 0] = (uint8_t)(limit & 0xFFu);
    mem[addr + 1] = (uint8_t)((limit >> 8) & 0xFFu);
    mem[addr + 2] = (uint8_t)(base & 0xFFu);
    mem[addr + 3] = (uint8_t)((base >> 8) & 0xFFu);
    mem[addr + 4] = (uint8_t)((base >> 16) & 0xFFu);
    mem[addr + 5] = access;
    mem[addr + 6] = (uint8_t)(((flags_hi & 0x0Fu) << 4) | ((limit >> 16) & 0x0Fu));
    mem[addr + 7] = (uint8_t)((base >> 24) & 0xFFu);
}

static void m2a_pm_cr_gdtr_idtr(void) {
    /* LGDT [0x500]; SGDT [0x510]; LIDT [0x520]; SIDT [0x530];
     * MOV CR0, eax; MOV ebx, CR0; MOV CR3, eax; MOV ecx, CR3; MOV CR4, eax; MOV edx, CR4 */
    static const uint8_t code[] = {
        0x0F, 0x01, 0x15, 0x00, 0x05, 0x00, 0x00, /* lgdt [0x500] */
        0x0F, 0x01, 0x05, 0x10, 0x05, 0x00, 0x00, /* sgdt [0x510] */
        0x0F, 0x01, 0x1D, 0x20, 0x05, 0x00, 0x00, /* lidt [0x520] */
        0x0F, 0x01, 0x0D, 0x30, 0x05, 0x00, 0x00, /* sidt [0x530] */
        0x0F, 0x22, 0xC0,                         /* mov cr0, eax */
        0x0F, 0x20, 0xC3,                         /* mov ebx, cr0 */
        0x0F, 0x22, 0xD8,                         /* mov cr3, eax */
        0x0F, 0x20, 0xD9,                         /* mov ecx, cr3 */
        0x0F, 0x22, 0xE0,                         /* mov cr4, eax */
        0x0F, 0x20, 0xE2,                         /* mov edx, cr4 */
    };
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    /* GDTR descriptor at 0x500: limit=0x0027, base=0x00001000 */
    g_mem[0x500] = 0x27;
    g_mem[0x501] = 0x00;
    g_mem[0x502] = 0x00;
    g_mem[0x503] = 0x10;
    g_mem[0x504] = 0x00;
    g_mem[0x505] = 0x00;
    /* IDTR descriptor at 0x520: limit=0x07FF, base=0x00002000 */
    g_mem[0x520] = 0xFF;
    g_mem[0x521] = 0x07;
    g_mem[0x522] = 0x00;
    g_mem[0x523] = 0x20;
    g_mem[0x524] = 0x00;
    g_mem[0x525] = 0x00;

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* lgdt */
    CHECK(g_cpu.gdtr.limit == 0x0027);
    CHECK(g_cpu.gdtr.base == 0x00001000);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* sgdt */
    CHECK(memcmp(g_mem + 0x510, g_mem + 0x500, 6) == 0);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* lidt */
    CHECK(g_cpu.idtr.limit == 0x07FF);
    CHECK(g_cpu.idtr.base == 0x00002000);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* sidt */
    CHECK(memcmp(g_mem + 0x530, g_mem + 0x520, 6) == 0);

    g_cpu.gpr[EXEC_AX] = 0x00000001u; /* CR0.PE = 1 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.cr[0] & 1u) == 1u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.gpr[EXEC_BX] & 1u) == 1u);

    g_cpu.gpr[EXEC_AX] = 0x00004000u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.cr[3] == 0x00004000u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_CX] == 0x00004000u);

    g_cpu.gpr[EXEC_AX] = 0x00000010u; /* CR4.PSE */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.cr[4] == 0x00000010u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_DX] == 0x00000010u);

    /* Reserved CR index (CR1) -> EXEC_ERR_UD */
    static const uint8_t bad_cr[] = {0x0F, 0x20, 0xC8}; /* mov eax, cr1 */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_cr, sizeof bad_cr);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(g_cpu.ip == 0x100);
}

static void m2a_pm_seg_cache_and_limits(void) {
    /* Load DS=0x08 (base=0x2000, limit=0x00FF) and SS=0x10 (base=0x3000, limit=0x00FF). */
    static const uint8_t code[] = {
        0x8E,
        0xD8, /* mov ds, eax (ax=0x08) */
        0x8E,
        0xD3, /* mov ss, ebx (bx=0x10) */
    };
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.cr[0] = 1u; /* PE=1 */
    g_cpu.gdtr.base = 0x1000;
    g_cpu.gdtr.limit = 0x0027;
    /* 0x08: present ring0 read/write data segment, base=0x2000, limit=0x00FF, 32-bit byte-gran */
    put_desc(g_mem, 0x1008, 0x2000, 0x00FF, 0x92, 0x4);
    /* 0x10: present ring0 read/write data segment (SS), base=0x3000, limit=0x00FF */
    put_desc(g_mem, 0x1010, 0x3000, 0x00FF, 0x92, 0x4);
    g_cpu.gpr[EXEC_AX] = 0x08;
    g_cpu.gpr[EXEC_BX] = 0x10;

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg[1] == 0x08);
    CHECK(g_cpu.seg_cache[EXEC_SEG_DS].valid);
    CHECK(g_cpu.seg_cache[EXEC_SEG_DS].base == 0x2000);
    CHECK(g_cpu.seg_cache[EXEC_SEG_DS].limit == 0x00FF);

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg[3] == 0x10);
    CHECK(g_cpu.seg_cache[EXEC_SEG_SS].valid);
    CHECK(g_cpu.seg_cache[EXEC_SEG_SS].base == 0x3000);
    CHECK(g_cpu.seg_cache[EXEC_SEG_SS].limit == 0x00FF);
}

static void m2a_pm_lldt_ltr_smsw_lmsw(void) {
    static const uint8_t code[] = {
        0x0F, 0x00, 0xD0, /* lldt ax (0x18) */
        0x0F, 0x00, 0xC3, /* sldt bx */
        0x0F, 0x00, 0xD9, /* ltr cx (0x20) */
        0x0F, 0x00, 0xCA, /* str dx */
        0x0F, 0x01, 0xE0, /* smsw ax */
        0x0F, 0x01, 0xF3, /* lmsw bx */
    };
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    g_cpu.gdtr.base = 0x1000;
    g_cpu.gdtr.limit = 0x002F;
    /* 0x18: LDT descriptor (type 0x2, P=1, sys=0x82) */
    put_desc(g_mem, 0x1018, 0x4000, 0x00FF, 0x82, 0x0);
    /* 0x20: 32-bit available TSS descriptor (type 0x9, P=1, sys=0x89) */
    put_desc(g_mem, 0x1020, 0x5000, 0x0067, 0x89, 0x0);
    g_cpu.gpr[EXEC_AX] = 0x18;
    g_cpu.gpr[EXEC_CX] = 0x20;
    g_cpu.cr[0] = 1u; /* PE=1 */

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* lldt */
    CHECK(g_cpu.ldtr.sel == 0x18);
    CHECK(g_cpu.ldtr.base == 0x4000);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* sldt */
    CHECK(g_cpu.gpr[EXEC_BX] == 0x18);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* ltr */
    CHECK(g_cpu.tr.sel == 0x20);
    CHECK(g_cpu.tr.base == 0x5000);
    CHECK((g_mem[0x1025] & 0x02u) != 0); /* TSS busy bit set */
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* str */
    CHECK(g_cpu.gpr[EXEC_DX] == 0x20);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* smsw */
    CHECK((g_cpu.gpr[EXEC_AX] & 1u) == 1u);
    g_cpu.gpr[EXEC_BX] = 0x0000u; /* LMSW cannot clear PE once set */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.cr[0] & 1u) == 1u);
}

static void m2a_pm_rollback(void) {
    static const uint8_t bad_sel[] = {0x8E, 0xD8}; /* mov ds, ax */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, bad_sel, sizeof bad_sel);
    g_cpu.cr[0] = 1u; /* PE=1 */
    g_cpu.gdtr.base = 0x1000;
    g_cpu.gdtr.limit = 0x0017;
    /* 0x08: valid DS */
    put_desc(g_mem, 0x1008, 0x2000, 0x00FF, 0x92, 0x4);
    /* 0x10: NOT present (P=0) */
    put_desc(g_mem, 0x1010, 0x3000, 0x00FF, 0x12, 0x4);
    g_cpu.seg[1] = 0x08;
    g_cpu.seg_cache[EXEC_SEG_DS].sel = 0x08;
    g_cpu.seg_cache[EXEC_SEG_DS].base = 0x2000;
    g_cpu.seg_cache[EXEC_SEG_DS].limit = 0x00FF;
    g_cpu.seg_cache[EXEC_SEG_DS].valid = true;

    /* Out-of-range selector -> EXEC_ERR_GP, state unchanged */
    g_cpu.gpr[EXEC_AX] = 0x20;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_GP);
    CHECK(g_cpu.ip == 0x100);
    CHECK(g_cpu.seg[1] == 0x08);
    CHECK(g_cpu.seg_cache[EXEC_SEG_DS].base == 0x2000);

    /* Not-present selector -> EXEC_ERR_NP, state unchanged */
    g_cpu.gpr[EXEC_AX] = 0x10;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_NP);
    CHECK(g_cpu.ip == 0x100);
    CHECK(g_cpu.seg[1] == 0x08);
    CHECK(g_cpu.seg_cache[EXEC_SEG_DS].base == 0x2000);
}

static void put_idt_gate32(uint8_t *mem, uint64_t idt_base, int vec, uint16_t sel, uint32_t off,
                           uint8_t type_attr) {
    uint64_t addr = idt_base + (uint64_t)(unsigned)vec * 8u;
    mem[addr + 0] = (uint8_t)(off & 0xFFu);
    mem[addr + 1] = (uint8_t)((off >> 8) & 0xFFu);
    mem[addr + 2] = (uint8_t)(sel & 0xFFu);
    mem[addr + 3] = (uint8_t)((sel >> 8) & 0xFFu);
    mem[addr + 4] = 0;
    mem[addr + 5] = type_attr;
    mem[addr + 6] = (uint8_t)((off >> 16) & 0xFFu);
    mem[addr + 7] = (uint8_t)((off >> 24) & 0xFFu);
}

static uint32_t get_u32_le(const uint8_t *mem, uint64_t addr) {
    return (uint32_t)mem[addr] | ((uint32_t)mem[addr + 1] << 8) | ((uint32_t)mem[addr + 2] << 16) |
           ((uint32_t)mem[addr + 3] << 24);
}

static void put_u32_le(uint8_t *mem, uint64_t addr, uint32_t val) {
    mem[addr + 0] = (uint8_t)(val & 0xFFu);
    mem[addr + 1] = (uint8_t)((val >> 8) & 0xFFu);
    mem[addr + 2] = (uint8_t)((val >> 16) & 0xFFu);
    mem[addr + 3] = (uint8_t)((val >> 24) & 0xFFu);
}

static void setup_pm32_flat(uint32_t eip, const uint8_t *code, size_t code_len) {
    setup_flat_mem(32, eip, g_mem, EXEC_MEM_SIZE, code, code_len);
    g_cpu.image_start = 0x100;
    g_cpu.image_len = 0x800;
    g_cpu.cr[0] = 1u; /* PE=1 */
    g_cpu.gdtr.base = 0x1000;
    g_cpu.gdtr.limit = 0x0037;
    g_cpu.idtr.base = 0x2000;
    g_cpu.idtr.limit = 0x07FF;
    /* 0x08: ring-0 code (base=0, limit=4G) */
    put_desc(g_mem, 0x1008, 0, 0xFFFFF, 0x9A, 0xC);
    /* 0x10: ring-0 data/stack (base=0, limit=4G) */
    put_desc(g_mem, 0x1010, 0, 0xFFFFF, 0x92, 0xC);
    /* 0x18: ring-3 code (base=0, limit=4G) */
    put_desc(g_mem, 0x1018, 0, 0xFFFFF, 0xFA, 0xC);
    /* 0x20: ring-3 data/stack (base=0, limit=4G) */
    put_desc(g_mem, 0x1020, 0, 0xFFFFF, 0xF2, 0xC);
    /* 0x28: 32-bit available TSS (base=0x5000, limit=0x67) */
    put_desc(g_mem, 0x1028, 0x5000, 0x0067, 0x89, 0x0);
    g_cpu.seg[0] = 0x08;
    g_cpu.seg[1] = 0x10;
    g_cpu.seg[2] = 0x10;
    g_cpu.seg[3] = 0x10;
    g_cpu.seg_cache[EXEC_SEG_CS] = (ExecSegCache){0x08, 0xFFFFFFFFu, 0, 0xC09Au, true};
    g_cpu.seg_cache[EXEC_SEG_DS] = (ExecSegCache){0x10, 0xFFFFFFFFu, 0, 0xC092u, true};
    g_cpu.seg_cache[EXEC_SEG_ES] = (ExecSegCache){0x10, 0xFFFFFFFFu, 0, 0xC092u, true};
    g_cpu.seg_cache[EXEC_SEG_SS] = (ExecSegCache){0x10, 0xFFFFFFFFu, 0, 0xC092u, true};
    g_cpu.cpl = 0;
    g_cpu.gpr[EXEC_SP] = 0x6000;
}

static void m2b_idt_int_and_iretd_same_ring(void) {
    static const uint8_t code[] = {
        0xFB,       /* sti */
        0xCD, 0x30, /* int 0x30 (interrupt gate -> clears IF) */
        0xCD, 0x31, /* int 0x31 (trap gate -> preserves IF) */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    /* Place IRETD handlers at 0x0300 and 0x0400. */
    g_mem[0x0300] = 0xCF;                                    /* iretd */
    g_mem[0x0400] = 0xCF;                                    /* iretd */
    put_idt_gate32(g_mem, 0x2000, 0x30, 0x08, 0x0300, 0x8E); /* 32-bit interrupt gate, DPL=0 */
    put_idt_gate32(g_mem, 0x2000, 0x31, 0x08, 0x0400, 0x8F); /* 32-bit trap gate, DPL=0 */

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* sti */
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) != 0);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* int 0x30 */
    CHECK(g_cpu.ip == 0x0300);
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) == 0);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 - 12);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0x103);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 4) == 0x08);
    CHECK((get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 8) & (1u << EXEC_F_IF)) != 0);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* iretd */
    CHECK(g_cpu.ip == 0x103);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) != 0);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* int 0x31 (trap gate) */
    CHECK(g_cpu.ip == 0x0400);
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) != 0); /* IF preserved */
    CHECK(exec_step(&g_cpu) == EXEC_OK);             /* iretd */
    CHECK(g_cpu.ip == 0x105);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
}

static void m2b_idt_exc_error_code_and_gp(void) {
    /* MOV DS, AX (with AX=0x40 -> #GP(0x40)) ; DIV EBX (with EBX=0 -> #DE) */
    static const uint8_t code[] = {
        0x8E,
        0xD8, /* mov ds, ax */
        0xF7,
        0xF3, /* div ebx */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    put_idt_gate32(g_mem, 0x2000, 0, 0x08, 0x0300, 0x8E);  /* #DE */
    put_idt_gate32(g_mem, 0x2000, 13, 0x08, 0x0400, 0x8E); /* #GP */
    g_mem[0x0300] = 0xCF;
    g_mem[0x0400] = 0xCF;

    g_cpu.gpr[EXEC_AX] = 0x40;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0400);
    CHECK(g_cpu.last_error_code == 0x40u);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 - 16);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0x40u);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 4) == 0x100u);

    /* Now test #DE (no error code). */
    g_cpu.ip = 0x102;
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.gpr[EXEC_AX] = 10;
    g_cpu.gpr[EXEC_DX] = 0;
    g_cpu.gpr[EXEC_BX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0300);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 - 12);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0x102u);
}

static void m2b_tss_ring3_to_ring0_and_iretd(void) {
    static const uint8_t code[] = {
        0xCD,
        0x30, /* int 0x30 from ring 3 */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    /* TSS at 0x5000: ESP0=0x7000, SS0=0x10 */
    put_u32_le(g_mem, 0x5004, 0x7000u);
    put_u32_le(g_mem, 0x5008, 0x0010u);
    g_cpu.tr = (ExecSegCache){0x28, 0x0067u, 0x5000u, 0x008Bu, true};
    /* Start in ring 3 */
    g_cpu.cpl = 3;
    g_cpu.seg[0] = 0x1B;
    g_cpu.seg[3] = 0x23;
    g_cpu.seg_cache[EXEC_SEG_CS] = (ExecSegCache){0x1B, 0xFFFFFFFFu, 0, 0xC0FAu, true};
    g_cpu.seg_cache[EXEC_SEG_SS] = (ExecSegCache){0x23, 0xFFFFFFFFu, 0, 0xC0F2u, true};
    g_cpu.gpr[EXEC_SP] = 0x6000;
    /* Interrupt gate DPL=3 so ring 3 may invoke INT 0x30 */
    put_idt_gate32(g_mem, 0x2000, 0x30, 0x08, 0x0300, 0xEE);
    g_mem[0x0300] = 0xCF; /* iretd */

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.cpl == 0);
    CHECK(g_cpu.seg[0] == 0x08);
    CHECK(g_cpu.seg[3] == 0x10);
    CHECK(g_cpu.ip == 0x0300);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x7000 - 20);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 0) == 0x102u);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 4) == 0x1Bu);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 12) == 0x6000u);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 16) == 0x23u);

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* iretd back to ring 3 */
    CHECK(g_cpu.cpl == 3);
    CHECK(g_cpu.seg[0] == 0x1B);
    CHECK(g_cpu.seg[3] == 0x23);
    CHECK(g_cpu.ip == 0x102);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
}

static void m2b_double_and_triple_fault(void) {
    static const uint8_t code[] = {0x8E, 0xD8}; /* mov ds, ax (AX=0x40 -> #GP) */
    setup_pm32_flat(0x100, code, sizeof code);
    /* Only #DF (vector 8) present; #GP (vector 13) missing -> escalates to #DF(0) */
    put_idt_gate32(g_mem, 0x2000, 8, 0x08, 0x0500, 0x8E);
    g_cpu.gpr[EXEC_AX] = 0x40;

    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0500);
    CHECK(g_cpu.last_error_code == 0u);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0u);

    /* Neither #GP nor #DF present -> triple fault halt */
    setup_pm32_flat(0x100, code, sizeof code);
    g_cpu.gpr[EXEC_AX] = 0x40;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_TRIPLE_FAULT);
    CHECK(g_cpu.halted);
}

static void m2b_far_jmp_call_ret_privilege(void) {
    /* CALLF 0x0008:0x00000200 ; JMPF 0x0008:0x00000250 */
    static const uint8_t code[] = {
        0x9A, 0x00, 0x02, 0x00, 0x00, 0x08, 0x00, /* call far 0x08:0x200 */
        0xEA, 0x50, 0x02, 0x00, 0x00, 0x08, 0x00, /* jmp far 0x08:0x250 */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    g_mem[0x0200] = 0xCB; /* retf */
    g_mem[0x0250] = 0x90; /* nop */

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* callf */
    CHECK(g_cpu.ip == 0x0200);
    CHECK(g_cpu.seg[0] == 0x08);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 - 8);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* retf */
    CHECK(g_cpu.ip == 0x107);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
    CHECK(exec_step(&g_cpu) == EXEC_OK); /* jmpf */
    CHECK(g_cpu.ip == 0x0250);

    /* Ring 3 CALLF to non-conforming ring 0 code segment -> #GP */
    setup_pm32_flat(0x100, code, sizeof code);
    put_idt_gate32(g_mem, 0x2000, 13, 0x08, 0x0400, 0x8E);
    g_cpu.cpl = 3;
    g_cpu.seg[0] = 0x1B;
    g_cpu.seg[3] = 0x23;
    g_cpu.seg_cache[EXEC_SEG_CS] = (ExecSegCache){0x1B, 0xFFFFFFFFu, 0, 0xC0FAu, true};
    g_cpu.seg_cache[EXEC_SEG_SS] = (ExecSegCache){0x23, 0xFFFFFFFFu, 0, 0xC0F2u, true};
    put_u32_le(g_mem, 0x5004, 0x7000u);
    put_u32_le(g_mem, 0x5008, 0x0010u);
    g_cpu.tr = (ExecSegCache){0x28, 0x0067u, 0x5000u, 0x008Bu, true};
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0400);
}

static void m2b_real_mode_regression(void) {
    /* Segmented 16-bit real-mode INT 0x20 / IRET still uses IVT when CR0.PE == 0. */
    static const uint8_t code[] = {0xCD, 0x20};
    memset(g_mem, 0, EXEC_MEM_SIZE);
    exec_init(&g_cpu, 16, 0x100, g_mem);
    g_cpu.segmented = true;
    g_cpu.a20_enabled = true;
    g_cpu.seg[0] = 0;
    g_cpu.seg[3] = 0;
    g_cpu.gpr[EXEC_SP] = 0x2000;
    exec_load_image(&g_cpu, code, sizeof code);
    g_cpu.image_len = 0x800;
    g_mem[0x20 * 4 + 0] = 0x00;
    g_mem[0x20 * 4 + 1] = 0x03;
    g_mem[0x20 * 4 + 2] = 0x00;
    g_mem[0x20 * 4 + 3] = 0x00;
    g_mem[0x0300] = 0xCF; /* iret */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0300);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x102);
}

static void put_u64_le(uint8_t *mem, uint64_t addr, uint64_t val) {
    put_u32_le(mem, addr, (uint32_t)(val & 0xFFFFFFFFULL));
    put_u32_le(mem, addr + 4, (uint32_t)(val >> 32));
}

static void m3_page32_4k_and_pse_4m(void) {
    /* MOV EAX, [0x7000] (4K page -> phys 0xC000) ; MOV [0x7004], EBX (sets D=1) ;
     * MOV ECX, [0x0040C100] (PSE 4M page -> phys 0xC100) */
    static const uint8_t code[] = {
        0xA1, 0x00, 0x70, 0x00, 0x00,       /* mov eax, [0x7000] */
        0x89, 0x1D, 0x04, 0x70, 0x00, 0x00, /* mov [0x7004], ebx */
        0x8B, 0x0D, 0x00, 0xC1, 0x40, 0x00, /* mov ecx, [0x0040C100] */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    /* PD at 0x8000, PT0 at 0x9000. Identity map 0x0000..0x6FFF and 0x8000..0xFFFF. */
    put_u32_le(g_mem, 0x8000, 0x9003u); /* PDE[0]: PT=0x9000, P|RW */
    for (uint32_t p = 0; p < 16; p++) {
        put_u32_le(g_mem, 0x9000 + p * 4u, (p * 0x1000u) | 0x003u);
    }
    /* Remap linear 0x7000 -> phys 0xC000 (P|RW, A=0, D=0). */
    put_u32_le(g_mem, 0x9000 + 7u * 4u, 0xC003u);
    /* PSE 4 MiB PDE[1] mapping 0x00400000 -> phys 0x00000000 (P|RW|PS). */
    put_u32_le(g_mem, 0x8004, 0x0083u);
    put_u32_le(g_mem, 0xC000, 0x11223344u);
    put_u32_le(g_mem, 0xC100, 0x55667788u);

    g_cpu.cr[3] = 0x8000u;
    g_cpu.cr[4] = (1ULL << 4);   /* CR4.PSE */
    g_cpu.cr[0] |= (1ULL << 31); /* CR0.PG = 1 */
    g_cpu.gpr[EXEC_BX] = 0xAABBCCDDu;

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x11223344u);
    CHECK((get_u32_le(g_mem, 0x9000 + 7u * 4u) & 0x20u) != 0); /* A=1 */
    CHECK((get_u32_le(g_mem, 0x9000 + 7u * 4u) & 0x40u) == 0); /* D=0 */

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(get_u32_le(g_mem, 0xC004) == 0xAABBCCDDu);
    CHECK((get_u32_le(g_mem, 0x9000 + 7u * 4u) & 0x40u) != 0); /* D=1 */

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_CX] == 0x55667788u);
    CHECK((get_u32_le(g_mem, 0x8004) & 0x20u) != 0); /* PSE PDE A=1 */
}

static void m3_page32_pae_2m_and_4k(void) {
    /* MOV EAX, [0x7000] (PAE 4K -> 0xC000) ; MOV EBX, [0x0020C200] (PAE 2M -> 0xC200) */
    static const uint8_t code[] = {
        0xA1, 0x00, 0x70, 0x00, 0x00,       /* mov eax, [0x7000] */
        0x8B, 0x1D, 0x00, 0xC2, 0x20, 0x00, /* mov ebx, [0x0020C200] */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    /* PDPT at 0xA000, PD0 at 0x8000, PT0 at 0x9000 */
    put_u64_le(g_mem, 0xA000, 0x8001ULL); /* PDPTE[0]: PD=0x8000, P */
    put_u64_le(g_mem, 0x8000, 0x9003ULL); /* PDE[0]: PT=0x9000, P|RW */
    for (uint64_t p = 0; p < 16; p++) {
        put_u64_le(g_mem, 0x9000 + p * 8u, (p * 0x1000ULL) | 0x003ULL);
    }
    put_u64_le(g_mem, 0x9000 + 7u * 8u, 0xC003ULL); /* 0x7000 -> 0xC000 */
    put_u64_le(g_mem, 0x8008, 0x0083ULL);           /* PDE[1]: 2M 0x200000 -> 0x0 */
    put_u32_le(g_mem, 0xC000, 0xCAFEBABEu);
    put_u32_le(g_mem, 0xC200, 0xDEADBEEFu);

    g_cpu.cr[3] = 0xA000u;
    g_cpu.cr[4] = (1ULL << 5);   /* CR4.PAE */
    g_cpu.cr[0] |= (1ULL << 31); /* CR0.PG */

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xCAFEBABEu);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0xDEADBEEFu);

    /* NX check: mark code page 0x0000..0x0FFF with NX bit (63) and enable EFER.NXE */
    g_cpu.efer = (1ULL << 11); /* EFER.NXE */
    g_cpu.idtr.base = 0;
    g_cpu.idtr.limit = 0x03FFu; /* default IDTR -> raw EXEC_ERR_PF */
    put_u64_le(g_mem, 0x9000, (1ULL << 63) | 0x003ULL);
    g_cpu.ip = 0x100;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_PF);
    CHECK(g_cpu.cr[2] == 0x100u);
    CHECK((g_cpu.last_error_code & 0x11u) == 0x11u); /* P=1 | I/D=1 */
}

static void m3_page64_4level_1g_2m_4k(void) {
    /* 64-bit: MOV EAX, [0x7000] (4K -> 0xC000);
     *         MOV EBX, [0x20C200] (2M -> 0xC200);
     *         MOV ECX, [0x4000C300] (1G -> 0xC300) */
    static const uint8_t code[] = {
        0x8B, 0x04, 0x25, 0x00, 0x70, 0x00, 0x00, /* mov eax, [0x7000] */
        0x8B, 0x1C, 0x25, 0x00, 0xC2, 0x20, 0x00, /* mov ebx, [0x20C200] */
        0x8B, 0x0C, 0x25, 0x00, 0xC3, 0x00, 0x40, /* mov ecx, [0x4000C300] */
    };
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, code, sizeof code);
    /* PML4=0xB000, PDPT=0xA000, PD=0x8000, PT=0x9000 */
    put_u64_le(g_mem, 0xB000, 0xA003ULL); /* PML4[0] -> PDPT */
    put_u64_le(g_mem, 0xA000, 0x8003ULL); /* PDPT[0] -> PD */
    put_u64_le(g_mem, 0xA008, 0x0083ULL); /* PDPT[1] -> 1 GiB page at phys 0 */
    put_u64_le(g_mem, 0x8000, 0x9003ULL); /* PD[0] -> PT */
    put_u64_le(g_mem, 0x8008, 0x0083ULL); /* PD[1] -> 2 MiB page at phys 0 */
    for (uint64_t p = 0; p < 16; p++) {
        put_u64_le(g_mem, 0x9000 + p * 8u, (p * 0x1000ULL) | 0x003ULL);
    }
    put_u64_le(g_mem, 0x9000 + 7u * 8u, 0xC003ULL);
    put_u32_le(g_mem, 0xC000, 0x12345678u);
    put_u32_le(g_mem, 0xC200, 0x23456789u);
    put_u32_le(g_mem, 0xC300, 0x3456789Au);

    g_cpu.cr[3] = 0xB000u;
    g_cpu.cr[4] = (1ULL << 5);               /* CR4.PAE */
    g_cpu.efer = (1ULL << 8) | (1ULL << 10); /* LME | LMA */
    g_cpu.cr[0] = (1ULL << 31) | 1ULL;       /* PG | PE */

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x12345678u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x23456789u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_CX] == 0x3456789Au);
}

/* ============================================================================
 * ADR-0324 M4: 64-bit long-mode system state tests (TC-558)
 * ============================================================================ */

static uint64_t get_u64_le(const uint8_t *buf, uint64_t off) {
    return (uint64_t)get_u32_le(buf, (uint32_t)off) |
           ((uint64_t)get_u32_le(buf, (uint32_t)off + 4u) << 32);
}

static void put_gdt_desc64(uint8_t *buf, uint32_t gdt_base, uint16_t sel, uint32_t base,
                           uint32_t limit, uint8_t access, uint8_t flags_hi) {
    uint32_t off = gdt_base + (uint32_t)(sel & ~7u);
    uint64_t d = ((uint64_t)(limit & 0xFFFFu)) | (((uint64_t)(base & 0xFFFFFFu)) << 16) |
                 ((uint64_t)access << 40) | (((uint64_t)((limit >> 16) & 0xFu)) << 48) |
                 ((uint64_t)(flags_hi & 0xF0u) << 48) | (((uint64_t)(base >> 24) & 0xFFu) << 56);
    put_u64_le(buf, off, d);
}

static void put_gdt_desc64_tss(uint8_t *buf, uint32_t gdt_base, uint16_t sel, uint64_t base,
                               uint32_t limit, uint8_t access) {
    uint32_t off = gdt_base + (uint32_t)(sel & ~7u);
    uint64_t lo = ((uint64_t)(limit & 0xFFFFu)) | (((base & 0xFFFFFFULL) << 16)) |
                  ((uint64_t)access << 40) | (((uint64_t)(limit >> 16) & 0xFu) << 48) |
                  (((base >> 24) & 0xFFULL) << 56);
    uint64_t hi = (base >> 32) & 0xFFFFFFFFULL;
    put_u64_le(buf, off, lo);
    put_u64_le(buf, off + 8u, hi);
}

static void put_idt_gate64(uint8_t *buf, uint32_t idt_base, int vec, uint16_t sel, uint64_t off,
                           uint8_t ist, uint8_t type_attr) {
    uint32_t a = idt_base + (uint32_t)vec * 16u;
    uint64_t lo = (off & 0xFFFFULL) | ((uint64_t)sel << 16) | ((uint64_t)(ist & 7u) << 32) |
                  ((uint64_t)type_attr << 40) | (((off >> 16) & 0xFFFFULL) << 48);
    uint64_t hi = (off >> 32) & 0xFFFFFFFFULL;
    put_u64_le(buf, a, lo);
    put_u64_le(buf, a + 8u, hi);
}

static void setup_lm64_flat(uint64_t org, const uint8_t *code, size_t len) {
    memset(g_mem, 0, sizeof g_mem);
    CHECK(exec_init_mem(&g_cpu, 64, org, g_mem, sizeof g_mem));
    exec_load_image(&g_cpu, code, len);
    /* GDT at 0x1000: 0x08 kernel code64 (DPL=0, L=1), 0x10 kernel data (DPL=0),
     * 0x18 user data (DPL=3), 0x20 user code64 (DPL=3, L=1), 0x28..0x37 TSS64 (16B). */
    put_gdt_desc64(g_mem, 0x1000, 0x08, 0, 0xFFFFFu, 0x9Au, 0xAFu);
    put_gdt_desc64(g_mem, 0x1000, 0x10, 0, 0xFFFFFu, 0x92u, 0xCFu);
    put_gdt_desc64(g_mem, 0x1000, 0x18, 0, 0xFFFFFu, 0xF2u, 0xCFu);
    put_gdt_desc64(g_mem, 0x1000, 0x20, 0, 0xFFFFFu, 0xFAu, 0xAFu);
    put_gdt_desc64_tss(g_mem, 0x1000, 0x28, 0x3000, 0x67u, 0x89u);
    /* Identity 4-level paging: PML4=0x8000, PDPT=0x9000 (1 GiB leaf at index 0). */
    put_u64_le(g_mem, 0x8000, 0x9007ULL);
    put_u64_le(g_mem, 0x9000, 0x0087ULL);
    g_cpu.gdtr.base = 0x1000;
    g_cpu.gdtr.limit = 0x003Fu;
    g_cpu.idtr.base = 0x2000;
    g_cpu.idtr.limit = 0x0FFFu;
    g_cpu.cr[3] = 0x8000;
    g_cpu.cr[4] = (1ULL << 5);                             /* CR4.PAE */
    g_cpu.efer = (1ULL << 8) | (1ULL << 10) | (1ULL << 0); /* LME | LMA | SCE */
    g_cpu.cr[0] = (1ULL << 31) | 1ULL;                     /* PG | PE */
    g_cpu.seg[0] = 0x08;
    g_cpu.seg[1] = 0x10;
    g_cpu.seg[2] = 0x10;
    g_cpu.seg[3] = 0x10;
    g_cpu.seg_cache[EXEC_SEG_CS].sel = 0x08;
    g_cpu.seg_cache[EXEC_SEG_CS].base = 0;
    g_cpu.seg_cache[EXEC_SEG_CS].limit = 0xFFFFFFFFu;
    g_cpu.seg_cache[EXEC_SEG_CS].attr = 0xAF9Au;
    g_cpu.seg_cache[EXEC_SEG_CS].valid = true;
    for (int i = EXEC_SEG_DS; i <= EXEC_SEG_GS; i++) {
        g_cpu.seg_cache[i].sel = 0x10;
        g_cpu.seg_cache[i].base = 0;
        g_cpu.seg_cache[i].limit = 0xFFFFFFFFu;
        g_cpu.seg_cache[i].attr = 0xCF92u;
        g_cpu.seg_cache[i].valid = true;
    }
    g_cpu.cpl = 0;
    g_cpu.gpr[EXEC_SP] = 0x6000;
}

static void m4_efer_lma_and_msr_rw(void) {
    static const uint8_t code[] = {
        0x0F,
        0x32, /* rdmsr */
        0x0F,
        0x30, /* wrmsr */
    };
    setup_lm64_flat(0x100, code, sizeof code);
    /* Read IA32_EFER (0xC0000080) */
    g_cpu.gpr[EXEC_CX] = 0xC0000080u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.gpr[EXEC_AX] & (1ULL << 10)) != 0); /* LMA=1 */
    CHECK((g_cpu.gpr[EXEC_AX] & (1ULL << 8)) != 0);  /* LME=1 */

    /* Write IA32_LSTAR (0xC0000082) with canonical address */
    g_cpu.ip = 0x102;
    g_cpu.gpr[EXEC_CX] = 0xC0000082u;
    g_cpu.gpr[EXEC_AX] = 0x00000400u;
    g_cpu.gpr[EXEC_DX] = 0xFFFF8000u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);

    /* Read back IA32_LSTAR */
    g_cpu.ip = 0x100;
    g_cpu.gpr[EXEC_AX] = 0;
    g_cpu.gpr[EXEC_DX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x00000400u);
    CHECK(g_cpu.gpr[EXEC_DX] == 0xFFFF8000u);

    /* Non-canonical write to IA32_LSTAR -> #GP(0) */
    g_cpu.ip = 0x102;
    g_cpu.gpr[EXEC_CX] = 0xC0000082u;
    g_cpu.gpr[EXEC_AX] = 0x00001000u;
    g_cpu.gpr[EXEC_DX] = 0x00010000u; /* non-canonical */
    put_idt_gate64(g_mem, 0x2000, 13, 0x08, 0x0500, 0, 0x8E);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0500);
    CHECK(g_cpu.last_error_code == 0);

    /* CPL=3 RDMSR -> #GP(0) (via TSS64.RSP0) */
    put_u64_le(g_mem, 0x3000 + 0x04u, 0x7000ULL);
    g_cpu.tr.sel = 0x28;
    g_cpu.tr.base = 0x3000;
    g_cpu.tr.limit = 0x67u;
    g_cpu.tr.attr = 0x008Bu;
    g_cpu.tr.valid = true;
    g_cpu.ip = 0x100;
    g_cpu.cpl = 3;
    g_cpu.gpr[EXEC_CX] = 0xC0000080u;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0500);
}

static void m4_canonical_address_check(void) {
    /* mov rax, [rbx] where rbx is non-canonical -> #GP(0), NOT #PF */
    static const uint8_t code[] = {0x48, 0x8B, 0x03};
    setup_lm64_flat(0x100, code, sizeof code);
    g_cpu.gpr[EXEC_BX] = 0x0001000000001000ULL;
    put_idt_gate64(g_mem, 0x2000, 13, 0x08, 0x0500, 0, 0x8E);
    put_idt_gate64(g_mem, 0x2000, 14, 0x08, 0x0600, 0, 0x8E);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0500); /* #GP, not #PF (0x0600) */
}

static void m4_idt64_ist_and_iretq(void) {
    static const uint8_t code[] = {
        0xCD,
        0x20, /* int 0x20 */
        0x48,
        0xCF, /* iretq */
    };
    setup_lm64_flat(0x100, code, sizeof code);
    /* TSS64 at 0x3000: IST1 at offset 0x24 = 0x7800, RSP0 at offset 0x04 = 0x7000 */
    put_u64_le(g_mem, 0x3000 + 0x04u, 0x7000ULL);
    put_u64_le(g_mem, 0x3000 + 0x24u, 0x7800ULL);
    g_cpu.tr.sel = 0x28;
    g_cpu.tr.base = 0x3000;
    g_cpu.tr.limit = 0x67u;
    g_cpu.tr.attr = 0x008Bu;
    g_cpu.tr.valid = true;

    put_idt_gate64(g_mem, 0x2000, 0x20, 0x08, 0x0400, 1 /* IST1 */, 0xEE /* DPL=3 intr */);
    g_cpu.cpl = 3;
    g_cpu.seg[0] = 0x23;
    g_cpu.seg[3] = 0x1B;
    g_cpu.gpr[EXEC_SP] = 0x5558ULL;
    g_cpu.flags = 0x0202ULL;

    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0400);
    CHECK(g_cpu.cpl == 0);
    CHECK((g_cpu.flags & (1ULL << 9)) == 0);                  /* IF cleared by interrupt gate */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x7800ULL - 40ULL);           /* 5 qwords pushed on IST1 */
    CHECK(get_u64_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0x102ULL); /* return RIP */

    /* Now execute IRETQ from handler */
    g_mem[0x0400] = 0x48;
    g_mem[0x0401] = 0xCF;
    g_cpu.image_start = 0x0100;
    g_cpu.image_len = 0x0500;
    g_cpu.ip = 0x0400;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x102ULL);
    CHECK(g_cpu.cpl == 3);
    CHECK(g_cpu.seg[0] == 0x23);
    CHECK(g_cpu.seg[3] == 0x1B);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5558ULL);
    CHECK((g_cpu.flags & (1ULL << 9)) != 0);
}

static void m4_swapgs_syscall_sysret(void) {
    static const uint8_t code[] = {
        0x0F, 0x01, 0xF8, /* swapgs */
        0x0F, 0x05,       /* syscall */
        0x48, 0x0F, 0x07, /* sysretq */
    };
    setup_lm64_flat(0x100, code, sizeof code);
    g_cpu.gs_base = 0x0000111122223333ULL;
    g_cpu.kernel_gs_base = 0xFFFF888800001000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gs_base == 0xFFFF888800001000ULL);
    CHECK(g_cpu.kernel_gs_base == 0x0000111122223333ULL);

    /* Configure STAR/LSTAR/SFMASK and run SYSCALL from CPL=3 */
    g_cpu.msr_star = ((uint64_t)0x0010ULL << 48) | ((uint64_t)0x0008ULL << 32);
    g_cpu.msr_lstar = 0x0000000000000400ULL;
    g_cpu.msr_sfmask = (1ULL << 9); /* clear IF */
    g_cpu.cpl = 3;
    g_cpu.flags = 0x0202ULL;
    g_cpu.ip = 0x103;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x0400ULL);
    CHECK(g_cpu.cpl == 0);
    CHECK(g_cpu.gpr[EXEC_CX] == 0x105ULL);
    CHECK(g_cpu.gpr[EXEC_R11] == 0x0202ULL);
    CHECK((g_cpu.flags & (1ULL << 9)) == 0);
    CHECK(g_cpu.seg[0] == 0x08);
    CHECK(g_cpu.seg[3] == 0x10);

    /* SYSRETQ returns to CPL=3, RIP=RCX, CS=0x23, SS=0x1B */
    g_cpu.ip = 0x105;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x105ULL);
    CHECK(g_cpu.cpl == 3);
    CHECK(g_cpu.seg[0] == 0x23);
    CHECK(g_cpu.seg[3] == 0x1B);
    CHECK((g_cpu.flags & (1ULL << 9)) != 0);
}

static void m4_sysenter_sysexit(void) {
    static const uint8_t code[] = {
        0x0F, 0x34,       /* sysenter */
        0x48, 0x0F, 0x35, /* sysexitq */
    };
    setup_lm64_flat(0x100, code, sizeof code);
    g_cpu.msr_sysenter_cs = 0x08;
    g_cpu.msr_sysenter_esp = 0x7000ULL;
    g_cpu.msr_sysenter_eip = 0x0400ULL;
    g_cpu.cpl = 3;
    g_cpu.flags = 0x0202ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.cpl == 0);
    CHECK(g_cpu.ip == 0x0400ULL);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x7000ULL);
    CHECK((g_cpu.flags & (1ULL << 9)) == 0);

    g_cpu.ip = 0x102;
    g_cpu.gpr[EXEC_DX] = 0x00000200ULL;
    g_cpu.gpr[EXEC_CX] = 0x00005000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.cpl == 3);
    CHECK(g_cpu.ip == 0x0200ULL);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5000ULL);
    CHECK(g_cpu.seg[0] == 0x2B); /* (0x08 + 32) | 3 */
    CHECK(g_cpu.seg[3] == 0x33); /* (0x08 + 40) | 3 */
}

static void m4_pushfq_popfq_cpl_masking(void) {
    static const uint8_t code[] = {
        0x9C, /* pushfq */
        0x9D, /* popfq */
    };
    setup_lm64_flat(0x100, code, sizeof code);
    /* CPL=3 trying to modify IF (bit 9) and IOPL (bits 12..13): must be masked. */
    g_cpu.cpl = 3;
    g_cpu.flags = 0x00000002ULL; /* IOPL=0, IF=0 */
    g_cpu.gpr[EXEC_SP] = 0x6000ULL;
    put_u64_le(g_mem, 0x6000ULL, 0x00003242ULL); /* IOPL=3, IF=1, ZF=1 */
    g_cpu.ip = 0x101;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.flags & (1ULL << 6)) != 0);     /* ZF updated */
    CHECK((g_cpu.flags & (1ULL << 9)) == 0);     /* IF unchanged at CPL=3 > IOPL=0 */
    CHECK(((g_cpu.flags >> 12) & 3ULL) == 0ULL); /* IOPL unchanged at CPL=3 */

    /* CPL=0 can modify both IF and IOPL, and PUSHFQ clears RF (bit 16) on push. */
    g_cpu.cpl = 0;
    g_cpu.ip = 0x101;
    g_cpu.gpr[EXEC_SP] = 0x6000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((g_cpu.flags & (1ULL << 9)) != 0);
    CHECK(((g_cpu.flags >> 12) & 3ULL) == 3ULL);
    g_cpu.flags |= (1ULL << 16); /* RF */
    g_cpu.ip = 0x100;
    g_cpu.gpr[EXEC_SP] = 0x6000ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK((get_u64_le(g_mem, 0x6000ULL - 8ULL) & (1ULL << 16)) == 0); /* RF cleared on push */
}

static void m3_page_fault_cr2_and_err_code(void) {
    static const uint8_t wr[] = {0x89, 0x1D, 0x00, 0x70, 0x00, 0x00}; /* mov [0x7000], ebx */
    setup_pm32_flat(0x100, wr, sizeof wr);
    put_u32_le(g_mem, 0x8000, 0x9007u); /* P|RW|US */
    for (uint32_t p = 0; p < 16; p++) {
        put_u32_le(g_mem, 0x9000 + p * 4u, (p * 0x1000u) | 0x007u);
    }
    /* Case 1: 0x7000 not present */
    put_u32_le(g_mem, 0x9000 + 7u * 4u, 0x0000u);
    put_idt_gate32(g_mem, 0x2000, 14, 0x08, 0x0400, 0x8E); /* #PF handler */
    g_cpu.cr[3] = 0x8000u;
    g_cpu.cr[0] |= (1ULL << 31);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0400);
    CHECK(g_cpu.cr[2] == 0x7000u);
    CHECK(g_cpu.last_error_code == 0x02u); /* P=0, W=1, U=0 */

    /* Case 2: read-only page + CR0.WP=1 supervisor write -> P=1, W=1, U=0 (0x03) */
    g_cpu.ip = 0x100;
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.cr[0] |= (1ULL << 16);                  /* CR0.WP */
    put_u32_le(g_mem, 0x9000 + 7u * 4u, 0xC001u); /* P=1, RW=0 */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0400);
    CHECK(g_cpu.cr[2] == 0x7000u);
    CHECK(g_cpu.last_error_code == 0x03u); /* P=1, W=1, U=0 */
}

static void m3_page_ad_rollback_and_invlpg(void) {
    /* 4-byte write at 0x7FFE crosses into non-present page 0x8000 -> rolls back A/D on 0x7000 */
    static const uint8_t code[] = {
        0x89, 0x1D, 0xFE, 0x7F, 0x00, 0x00,       /* mov [0x7FFE], ebx */
        0x0F, 0x01, 0x3D, 0x00, 0x70, 0x00, 0x00, /* invlpg [0x7000] */
        0x0F, 0x22, 0xD8,                         /* mov cr3, eax */
    };
    setup_pm32_flat(0x100, code, sizeof code);
    put_u32_le(g_mem, 0x8000, 0x9003u);
    for (uint32_t p = 0; p < 16; p++) {
        put_u32_le(g_mem, 0x9000 + p * 4u, (p * 0x1000u) | 0x003u);
    }
    put_u32_le(g_mem, 0x9000 + 7u * 4u, 0xC003u); /* 0x7000 valid, A=0, D=0 */
    put_u32_le(g_mem, 0x9000 + 8u * 4u, 0x0000u); /* 0x8000 not present */
    g_cpu.cr[3] = 0x8000u;
    g_cpu.cr[0] |= (1ULL << 31);
    g_cpu.idtr.base = 0;
    g_cpu.idtr.limit = 0x03FFu; /* default IDTR -> returns raw EXEC_ERR_PF */

    CHECK(exec_step(&g_cpu) == EXEC_ERR_PF);
    CHECK(g_cpu.cr[2] == 0x8000u);
    CHECK((get_u32_le(g_mem, 0x9000 + 7u * 4u) & 0x60u) == 0u); /* A/D rolled back! */

    /* Now test INVLPG and MOV CR3 TLB flush counters. */
    g_cpu.ip = 0x106;
    g_cpu.gpr[EXEC_AX] = 0x8000u;
    put_u32_le(g_mem, 0x9000 + 8u * 4u, 0x8003u); /* restore 0x8000 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.invlpg_count == 1u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.tlb_flush_count >= 1u);
}

static void m3_paging_disabled_regression(void) {
    static const uint8_t code[] = {0xA1, 0x00, 0x70, 0x00, 0x00}; /* mov eax, [0x7000] */
    setup_pm32_flat(0x100, code, sizeof code);
    put_u32_le(g_mem, 0x7000, 0x01020304u);
    CHECK((g_cpu.cr[0] & (1ULL << 31)) == 0);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x01020304u);
}

static void phase24_shld_shrd(void) {
    /* ADR-0325 D1: 0F A4/A5 SHLD and 0F AC/AD SHRD (i386-gated). */
    static const uint8_t shld_ax_bx_4[] = {0x0F, 0xA4, 0xD8, 0x04};
    static const uint8_t shrd_ax_bx_4[] = {0x0F, 0xAC, 0xD8, 0x04};
    static const uint8_t shld_ax_bx_1[] = {0x0F, 0xA4, 0xD8, 0x01};
    static const uint8_t shrd_ax_bx_1[] = {0x0F, 0xAC, 0xD8, 0x01};
    static const uint8_t shld_cl[] = {0x0F, 0xA5, 0xD8};
    static const uint8_t shrd_cl[] = {0x0F, 0xAD, 0xD8};
    static const uint8_t shld_17[] = {0x0F, 0xA4, 0xD8, 0x11};
    static const uint8_t shld_66[] = {0x66, 0x0F, 0xA4, 0xD8, 0x08};
    static const uint8_t shld_64[] = {0x48, 0x0F, 0xA4, 0xD8, 0x04};
    static const uint8_t shrd_64[] = {0x48, 0x0F, 0xAC, 0xD8, 0x04};
    static const uint8_t lock_shld[] = {0xF0, 0x0F, 0xA4, 0xD8, 0x04};
    static const uint8_t rep_shrd[] = {0xF3, 0x0F, 0xAD, 0xD8};
    const CpuDef *c8086 = cpu_lookup("8086");
    const CpuDef *c386 = cpu_lookup("386dx");
    CHECK(c8086 != NULL && c386 != NULL);

    /* SHLD AX, BX, 4: (0x1234 << 4) | (0xABCD >> 12) = 0x234A;
     * CF = bit12(AX) = 1; SF=0, ZF=0, PF=0 (0x4A -> 3 ones); OF/AF unchanged; BX unchanged. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shld_ax_bx_4, sizeof shld_ax_bx_4);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_BX] = 0xABCD;
    exec_flag_set(&g_cpu, EXEC_F_OF, 1);
    exec_flag_set(&g_cpu, EXEC_F_AF, 1);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x234A && g_cpu.gpr[EXEC_BX] == 0xABCD);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(g_cpu.ip == 0x104);

    /* SHRD AX, BX, 4: (0x1234 >> 4) | (0xABCD << 12) & 0xFFFF = 0xD123;
     * CF = bit3(AX) = 0; SF=1, ZF=0, PF=0 (0x23 -> 3 ones); OF/AF unchanged. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shrd_ax_bx_4, sizeof shrd_ax_bx_4);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_BX] = 0xABCD;
    exec_flag_set(&g_cpu, EXEC_F_OF, 1);
    exec_flag_set(&g_cpu, EXEC_F_AF, 0);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xD123 && g_cpu.gpr[EXEC_BX] == 0xABCD);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 0);

    /* count == 1 OF: SHLD result MSB XOR CF = 0 XOR 1 = 1, ZF=1 (result 0). */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shld_ax_bx_1, sizeof shld_ax_bx_1);
    g_cpu.gpr[EXEC_AX] = 0x8000;
    g_cpu.gpr[EXEC_BX] = 0x0001;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0000 && g_cpu.gpr[EXEC_BX] == 0x0001);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 1);

    /* count == 1 OF: SHRD original destination MSB XOR CF = 0 XOR 1 = 1. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shrd_ax_bx_1, sizeof shrd_ax_bx_1);
    g_cpu.gpr[EXEC_AX] = 0x0001;
    g_cpu.gpr[EXEC_BX] = 0x8001;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x8000 && g_cpu.gpr[EXEC_BX] == 0x8001);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_SF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_ZF) == 0);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_PF) == 1);

    /* CL count masked to 0 (0x20 & 0x1F): no value or flag change. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shld_cl, sizeof shld_cl);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_BX] = 0xABCD;
    g_cpu.gpr[EXEC_CX] = 0x0020;
    exec_flag_set(&g_cpu, EXEC_F_CF, 1);
    exec_flag_set(&g_cpu, EXEC_F_AF, 1);
    exec_flag_set(&g_cpu, EXEC_F_OF, 0);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1234 && g_cpu.gpr[EXEC_BX] == 0xABCD);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_AF) == 1);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_OF) == 0);

    /* CL count 4 for SHRD matches imm8 = 4. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shrd_cl, sizeof shrd_cl);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_BX] = 0xABCD;
    g_cpu.gpr[EXEC_CX] = 0x0004;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xD123 && exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    /* SDM-undefined 16-bit count > 16: ADR-0289 convention (CF = 0); ADR-0325 D1 defers to it. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shld_17, sizeof shld_17);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_BX] = 0xABCD;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x579A && g_cpu.gpr[EXEC_BX] == 0xABCD);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    /* 0x66 in 16-bit mode -> 32-bit operand: (0x12345678 << 8) | (0x9ABCDEF0 >> 24) = 0x3456789A.
     */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shld_66, sizeof shld_66);
    g_cpu.gpr[EXEC_AX] = 0x12345678u;
    g_cpu.gpr[EXEC_BX] = 0x9ABCDEF0u;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x3456789Au && g_cpu.gpr[EXEC_BX] == 0x9ABCDEF0u);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    /* REX.W in 64-bit mode -> 64-bit operand. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, shld_64, sizeof shld_64);
    g_cpu.gpr[EXEC_AX] = 0x0123456789ABCDEFull;
    g_cpu.gpr[EXEC_BX] = 0xFEDCBA9876543210ull;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x123456789ABCDEFFull);
    CHECK(g_cpu.gpr[EXEC_BX] == 0xFEDCBA9876543210ull);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 0);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, shrd_64, sizeof shrd_64);
    g_cpu.gpr[EXEC_AX] = 0x0123456789ABCDEFull;
    g_cpu.gpr[EXEC_BX] = 0xFEDCBA9876543210ull;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x00123456789ABCDEull);
    CHECK(exec_flag_get(&g_cpu, EXEC_F_CF) == 1);

    /* Rejections: i8086 #UD, LOCK/REP unsupported, state unchanged. */
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, shld_ax_bx_4, sizeof shld_ax_bx_4);
    g_cpu.profile = c8086;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
    CHECK(g_cpu.ip == 0x100);
    g_cpu.profile = c386;
    g_cpu.gpr[EXEC_AX] = 0x1234;
    g_cpu.gpr[EXEC_BX] = 0xABCD;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x234A);

    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, lock_shld, sizeof lock_shld);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(g_cpu.ip == 0x100 && g_cpu.gpr[EXEC_AX] == 0x1234);
    setup_flat_mem(16, 0x100, g_mem, EXEC_MEM_SIZE, rep_shrd, sizeof rep_shrd);
    g_cpu.gpr[EXEC_AX] = 0x1234;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    CHECK(g_cpu.ip == 0x100 && g_cpu.gpr[EXEC_AX] == 0x1234);
}

static void phase24_lfs_lgs(void) {
    /* ADR-0325 D2: 0F B4 LFS and 0F B5 LGS (segmented 16-bit real mode). */
    static const uint8_t lfs_bx[] = {0x0F, 0xB4, 0x1E, 0x20, 0x01}; /* lfs bx, [0x0120] */
    static const uint8_t lgs_bx[] = {0x0F, 0xB5, 0x1E, 0x20, 0x01}; /* lgs bx, [0x0120] */
    static const uint8_t lfs_es[] = {0x26, 0x0F, 0xB4, 0x1E, 0x20, 0x01};
    static const uint8_t lfs_reg[] = {0x0F, 0xB4, 0xE0};
    static const uint8_t lfs_66[] = {0x66, 0x0F, 0xB4, 0x1E, 0x20, 0x01};
    static const uint8_t lfs_67_far[] = {0x67, 0x0F, 0xB4, 0x05, 0x00, 0x00, 0x01, 0x00};
    uint8_t seg_mem[0x20000];
    const CpuDef *c8086 = cpu_lookup("8086");
    const CpuDef *c386 = cpu_lookup("386dx");
    CHECK(c8086 != NULL && c386 != NULL);

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_bx, sizeof lfs_bx);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0100; /* DS -> 0x1000 */
    seg_mem[0x1120] = 0x00;
    seg_mem[0x1121] = 0x08; /* off16 = 0x0800 */
    seg_mem[0x1122] = 0x00;
    seg_mem[0x1123] = 0x02; /* sel16 = 0x0200 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x0800);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x0200);
    CHECK(g_cpu.fs_base == 0x2000u);
    CHECK(g_cpu.ip == 0x105);

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lgs_bx, sizeof lgs_bx);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0100;
    seg_mem[0x1120] = 0xFE;
    seg_mem[0x1121] = 0x0F; /* off16 = 0x0FFE */
    seg_mem[0x1122] = 0x00;
    seg_mem[0x1123] = 0x03; /* sel16 = 0x0300 */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x0FFE);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0300);
    CHECK(g_cpu.gs_base == 0x3000u);

    /* ES: override */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_es, sizeof lfs_es);
    g_cpu.segmented = true;
    g_cpu.seg[2] = 0x0200; /* ES -> 0x2000 */
    seg_mem[0x2120] = 0x34;
    seg_mem[0x2121] = 0x12;
    seg_mem[0x2122] = 0x00;
    seg_mem[0x2123] = 0x04;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x1234 && g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x0400);

    /* Profile gate: real-mode IVT #UD delivery (vector 6) on 8086. */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_bx, sizeof lfs_bx);
    g_cpu.segmented = true;
    g_cpu.profile = c8086;
    seg_mem[0x18] = 0x00;
    seg_mem[0x19] = 0x30; /* IVT[6].IP = 0x3000 */
    g_cpu.gpr[EXEC_SP] = 0xFFF0;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x3000 && g_cpu.seg_cache[EXEC_SEG_FS].sel == 0);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_bx, sizeof lfs_bx);
    g_cpu.segmented = true;
    g_cpu.profile = c386;
    g_cpu.seg[1] = 0x0100;
    seg_mem[0x1120] = 0x00;
    seg_mem[0x1121] = 0x08;
    seg_mem[0x1122] = 0x00;
    seg_mem[0x1123] = 0x02;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x0800 && g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x0200);

    /* Rejections: flat 16, 32, 64, mod=3, 0x66, addr32 > 0xFFFC, memory range. */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_bx, sizeof lfs_bx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, seg_mem, sizeof seg_mem, lfs_bx, sizeof lfs_bx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, seg_mem, sizeof seg_mem, lfs_bx, sizeof lfs_bx);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_reg, sizeof lfs_reg);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_66, sizeof lfs_66);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_67_far, sizeof lfs_67_far);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    setup_flat_mem(16, 0x100, seg_mem, 0x10000, lfs_bx, sizeof lfs_bx);
    g_cpu.segmented = true;
    g_cpu.a20_enabled = true;
    g_cpu.seg[1] = 0xFFFF; /* linear 0x100110 > mem_size 0x10000 */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    CHECK(g_cpu.gpr[EXEC_BX] == 0 && g_cpu.seg_cache[EXEC_SEG_FS].sel == 0);
}

static void phase24_push_pop_fs_gs(void) {
    /* ADR-0325 D3: 0F A0/A8 PUSH FS/GS and 0F A1/A9 POP FS/GS. */
    static const uint8_t push_fs[] = {0x0F, 0xA0};
    static const uint8_t push_gs[] = {0x0F, 0xA8};
    static const uint8_t pop_fs[] = {0x0F, 0xA1};
    static const uint8_t pop_gs[] = {0x0F, 0xA9};
    static const uint8_t code_gs_pop[] = {0x0F, 0xA0, 0x0F, 0xA9};
    static const uint8_t lock_push_fs[] = {0xF0, 0x0F, 0xA0};
    uint8_t seg_mem[0x10000];
    const CpuDef *c8086 = cpu_lookup("8086");
    CHECK(c8086 != NULL);

    /* Segmented 16-bit PUSH FS / POP GS round trip. */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, code_gs_pop, sizeof code_gs_pop);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x0200;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x04FE);
    CHECK(seg_mem[0x04FE] == 0x00 && seg_mem[0x04FF] == 0x02);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x0500);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0200 && g_cpu.gs_base == 0x2000u);

    /* PUSH GS / POP FS round trip. */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, push_gs, sizeof push_gs);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x0500;
    g_cpu.seg_cache[EXEC_SEG_GS].sel = 0x0300;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x04FE && seg_mem[0x04FF] == 0x03);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, pop_fs, sizeof pop_fs);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_SP] = 0x04FE;
    seg_mem[0x04FE] = 0x00;
    seg_mem[0x04FF] = 0x03; /* selector pushed by PUSH GS above */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x0500);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x0300 && g_cpu.fs_base == 0x3000u);

    /* 32-bit flat mode: 16-bit selector zero-extended to stack width 4. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, push_fs, sizeof push_fs);
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x0200;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5FFC);
    CHECK(get_u32_le(g_mem, 0x5FFC) == 0x00000200u);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, pop_gs, sizeof pop_gs);
    g_cpu.gpr[EXEC_SP] = 0x5FFC;
    put_u32_le(g_mem, 0x5FFC, 0x00000200u); /* selector pushed by PUSH FS above */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 && g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0200);

    /* PM32 POP FS: valid ring-0 data selector loads seg_cache[FS]; system selector -> #GP(0x28). */
    setup_pm32_flat(0x100, pop_fs, sizeof pop_fs);
    put_u32_le(g_mem, 0x6000, 0x10u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6004);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x10u && g_cpu.seg_cache[EXEC_SEG_FS].valid);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].limit == 0xFFFFFFFFu);

    setup_pm32_flat(0x100, pop_gs, sizeof pop_gs);
    put_u32_le(g_mem, 0x6000, 0x28u);                      /* TSS system descriptor */
    put_idt_gate32(g_mem, 0x2000, 13, 0x08, 0x0300, 0x8E); /* #GP gate */
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0300 && g_cpu.last_error_code == 0x28u);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0);

    /* 64-bit flat mode (ADR-0326 D3): PUSH/POP FS/GS use 8-byte stack slots. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, push_fs, sizeof push_fs);
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x0200;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5FF8);
    CHECK(get_u64_le(g_mem, 0x5FF8) == 0x0000000000000200ULL);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, pop_gs, sizeof pop_gs);
    g_cpu.gpr[EXEC_SP] = 0x5FF8;
    put_u64_le(g_mem, 0x5FF8, 0x0000000000000210ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 && g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0210);

    /* Failure paths: i8086 gate, LOCK, and stack memory range all leave state
     * unchanged through step rollback. */
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, push_fs, sizeof push_fs);
    g_cpu.segmented = true;
    g_cpu.profile = c8086;
    seg_mem[0x18] = 0x00;
    seg_mem[0x19] = 0x30; /* IVT[6].IP = 0x3000 */
    g_cpu.gpr[EXEC_SP] = 0xFFF0;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x3000 && g_cpu.seg_cache[EXEC_SEG_FS].sel == 0);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lock_push_fs, sizeof lock_push_fs);
    g_cpu.segmented = true;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, pop_gs, sizeof pop_gs);
    g_cpu.segmented = true;
    g_cpu.a20_enabled = true;
    g_cpu.seg[3] = 0xFFFF; /* SS base 0xFFFF0 + SP 0xFFFF = 0x10FFEF > 0xFFFF */
    g_cpu.gpr[EXEC_SP] = 0xFFFF;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
    CHECK(g_cpu.gpr[EXEC_SP] == 0xFFFF && g_cpu.seg_cache[EXEC_SEG_GS].sel == 0 &&
          g_cpu.ip == 0x100);
}

static void phase24_fs_gs_prefix(void) {
    /* ADR-0325 D4: 0x64/0x65 prefix in segmented 16-bit mode uses seg_cache[4/5].sel << 4. */
    static const uint8_t mov_fs[] = {0x64, 0xA1, 0x10, 0x00}; /* mov ax, [fs:0x0010] */
    static const uint8_t mov_gs[] = {0x65, 0xA1, 0x10, 0x00}; /* mov ax, [gs:0x0010] */
    static const uint8_t lfs_then_load[] = {
        0x0F, 0xB4, 0x1E, 0x20, 0x01, /* lfs bx, [0x0120] */
        0x64, 0x8B, 0x07,             /* mov ax, [fs:bx] */
    };
    static const uint8_t mov_fs_a20[] = {0x64, 0xA1, 0x20, 0x00};
    static const uint8_t mov_fs_32[] = {0x64, 0xA1, 0x10, 0x00, 0x00, 0x00};
    static const uint8_t mov_fs_64[] = {
        0x64, 0xA1, 0x10, 0x00, 0x00, 0x00,
        0x00, 0x00, 0x00, 0x00, 0x00}; /* mov eax, [fs:qword 0x10] */
    uint8_t seg_mem[0x20000];

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_fs, sizeof mov_fs);
    g_cpu.segmented = true;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x0200; /* base 0x2000 */
    g_cpu.fs_base = 0x2000u;
    seg_mem[0x2010] = 0x34;
    seg_mem[0x2011] = 0x12;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x1234);

    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_gs, sizeof mov_gs);
    g_cpu.segmented = true;
    g_cpu.seg_cache[EXEC_SEG_GS].sel = 0x0300; /* base 0x3000 */
    g_cpu.gs_base = 0x3000u;
    seg_mem[0x3010] = 0x78;
    seg_mem[0x3011] = 0x56;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x5678);

    /* LFS selector becomes immediately usable through 0x64. */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, lfs_then_load, sizeof lfs_then_load);
    g_cpu.segmented = true;
    g_cpu.seg[1] = 0x0100;
    seg_mem[0x1120] = 0x10;
    seg_mem[0x1121] = 0x00; /* off16 = 0x0010 */
    seg_mem[0x1122] = 0x00;
    seg_mem[0x1123] = 0x04; /* FS = 0x0400 -> base 0x4000 */
    seg_mem[0x4010] = 0xAB;
    seg_mem[0x4011] = 0xCD;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_BX] == 0x0010 && g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x0400);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xCDAB);

    /* A20 disabled forces bit 20 to zero: (0xFFFF << 4) + 0x20 = 0x100010 -> 0x00010. */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_fs_a20, sizeof mov_fs_a20);
    g_cpu.segmented = true;
    g_cpu.a20_enabled = false;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0xFFFF;
    g_cpu.fs_base = 0xFFFF0ull;
    seg_mem[0x00010] = 0x5A;
    seg_mem[0x00011] = 0xA5;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xA55A);

    /* 32-bit flat mode still rejects 0x64; 64-bit fs_base overrides stay unchanged. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mov_fs_32, sizeof mov_fs_32);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mov_fs_64, sizeof mov_fs_64);
    g_cpu.fs_base = 0x1000u;
    put_u32_le(g_mem, 0x1010, 0x11223344u);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x11223344u); /* EAX load zero-extends RAX (ADR-0300) */
}

static void phase25_mov_sreg_fsgs_width(void) {
    /* ADR-0326 D1: 0x8C/0x8E FS/GS slots and 0x8C register-destination width (BUG-098). */
    static const uint8_t mov_fs_ax[] = {0x8E, 0xE0};        /* mov fs, ax */
    static const uint8_t mov_gs_ax[] = {0x8E, 0xE8};        /* mov gs, ax */
    static const uint8_t rexw_gs_ax[] = {0x48, 0x8E, 0xE8}; /* REX.W ignored: mov gs, ax */
    static const uint8_t mov_ax_fs[] = {0x8C, 0xE0};        /* mov ax, fs */
    static const uint8_t mov_ax_gs[] = {0x8C, 0xE8};        /* mov ax, gs */
    static const uint8_t mov_es_eax[] = {0x8C, 0xC0};       /* mov eax, es */
    static const uint8_t mov_es_rax[] = {0x48, 0x8C, 0xC0}; /* mov rax, es */
    static const uint8_t mov_es_eax16[] = {0x66, 0x8C, 0xC0};
    static const uint8_t mov_es_mem32[] = {0x8C, 0x03};       /* mov [ebx], es */
    static const uint8_t mov_es_mem64[] = {0x48, 0x8C, 0x03}; /* mov [rbx], es */
    uint8_t seg_mem[0x10000];

    /* Segmented 16-bit real mode: 8E loads FS/GS selector and base = sel << 4. */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_fs_ax, sizeof mov_fs_ax);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_AX] = 0x0200;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x0200);
    CHECK(g_cpu.fs_base == 0x2000u);
    CHECK(g_cpu.seg[2] == 0 && g_cpu.seg[3] == 0); /* ES/SS untouched */

    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_gs_ax, sizeof mov_gs_ax);
    g_cpu.segmented = true;
    g_cpu.gpr[EXEC_AX] = 0x0340;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0340);
    CHECK(g_cpu.gs_base == 0x3400u);

    /* 8C E0/E8: 16-bit register destination reads seg_cache[4/5].sel. */
    memset(seg_mem, 0, sizeof seg_mem);
    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_ax_fs, sizeof mov_ax_fs);
    g_cpu.segmented = true;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x0234;
    g_cpu.gpr[EXEC_AX] = 0x1234FFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x12340234ULL); /* 16-bit write keeps upper bits */

    setup_flat_mem(16, 0x100, seg_mem, sizeof seg_mem, mov_ax_gs, sizeof mov_ax_gs);
    g_cpu.segmented = true;
    g_cpu.seg_cache[EXEC_SEG_GS].sel = 0x0345;
    g_cpu.gpr[EXEC_AX] = 0;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x0345ULL);

    /* 32-bit flat: 8C C0 writes the full 32-bit register (BUG-098). */
    setup_bits(32, 0x100, mov_es_eax, sizeof mov_es_eax);
    g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
    g_cpu.seg[2] /* ES */ = 0x002B;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x112233440000002BULL);

    /* 64-bit: 8C C0 (no REX.W) and 48 8C C0 zero-extend to 64 bits; 66 keeps upper bits. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mov_es_eax, sizeof mov_es_eax);
    g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
    g_cpu.seg[2] /* ES */ = 0x002B;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x000000000000002BULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mov_es_rax, sizeof mov_es_rax);
    g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
    g_cpu.seg[2] = 0x002B;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x000000000000002BULL);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mov_es_eax16, sizeof mov_es_eax16);
    g_cpu.gpr[EXEC_AX] = 0x1122334455667788ULL;
    g_cpu.seg[2] = 0x002B;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x112233445566002BULL);

    /* Memory destination always writes 2 bytes regardless of 66/REX.W. */
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, mov_es_mem32, sizeof mov_es_mem32);
    g_cpu.gpr[EXEC_BX] = 0x2000;
    g_cpu.seg[2] = 0x002B;
    g_mem[0x2000] = 0xAA;
    g_mem[0x2001] = 0xAA;
    g_mem[0x2002] = 0xAA;
    g_mem[0x2003] = 0xAA;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_mem[0x2000] == 0x2B && g_mem[0x2001] == 0x00);
    CHECK(g_mem[0x2002] == 0xAA && g_mem[0x2003] == 0xAA);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, mov_es_mem64, sizeof mov_es_mem64);
    g_cpu.gpr[EXEC_BX] = 0x2000;
    g_cpu.seg[2] = 0x002B;
    g_mem[0x2000] = 0xAA;
    g_mem[0x2001] = 0xAA;
    g_mem[0x2002] = 0xAA;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_mem[0x2000] == 0x2B && g_mem[0x2001] == 0x00 && g_mem[0x2002] == 0xAA);

    /* 32-bit flat: 8E E0/E8 write only the selector cache (no fs_base/gs_base in non-PM). */
    setup_bits(32, 0x100, mov_fs_ax, sizeof mov_fs_ax);
    g_cpu.gpr[EXEC_AX] = 0x55551234ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x1234);
    CHECK(g_cpu.fs_base == 0);

    setup_bits(32, 0x100, mov_gs_ax, sizeof mov_gs_ax);
    g_cpu.gpr[EXEC_AX] = 0x55551234ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x1234);

    /* PM32: 8E E0 loads the FS descriptor through exec_i_pm_load_seg. */
    setup_pm32_flat(0x100, mov_fs_ax, sizeof mov_fs_ax);
    put_desc(g_mem, 0x1030, 0x12345000u, 0xFFFFF, 0x92, 0xC);
    g_cpu.gpr[EXEC_AX] = 0x0030;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x30);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].base == 0x12345000u);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].limit == 0xFFFFFFFFu);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].valid);
    CHECK(g_mem[0x1035] == 0x93); /* accessed bit set */

    /* PM32 system selector -> #GP(0x28) delivered through IDT, FS unchanged. */
    setup_pm32_flat(0x100, mov_fs_ax, sizeof mov_fs_ax);
    put_idt_gate32(g_mem, 0x2000, 13, 0x08, 0x0300, 0x8E);
    g_cpu.gpr[EXEC_AX] = 0x0028;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0300 && g_cpu.last_error_code == 0x28u);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0);

    /* PM32 default IDT: fallback #GP with full rollback. */
    setup_pm32_flat(0x100, mov_fs_ax, sizeof mov_fs_ax);
    g_cpu.idtr.base = 0;
    g_cpu.idtr.limit = 0x03FFu;
    g_cpu.gpr[EXEC_AX] = 0x0028;
    {
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_GP);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* LM: 8E E0 loads FS and syncs fs_base from the descriptor base. */
    setup_lm64_flat(0x100, mov_fs_ax, sizeof mov_fs_ax);
    put_gdt_desc64(g_mem, 0x1000, 0x30, 0x12345000u, 0xFFFFFu, 0x92u, 0xCFu);
    g_cpu.gpr[EXEC_AX] = 0x0030;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x30);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].base == 0x12345000u);
    CHECK(g_cpu.fs_base == 0x12345000ULL);

    /* LM: REX.W is ignored for 8E (source stays r/m16); GS load syncs gs_base. */
    setup_lm64_flat(0x100, rexw_gs_ax, sizeof rexw_gs_ax);
    put_gdt_desc64(g_mem, 0x1000, 0x30, 0x12345000u, 0xFFFFFu, 0x92u, 0xCFu);
    g_cpu.gpr[EXEC_AX] = 0x0030;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x30);
    CHECK(g_cpu.gs_base == 0x12345000ULL);

    /* LM: null selector marks the cache invalid and syncs base to 0. */
    setup_lm64_flat(0x100, mov_fs_ax, sizeof mov_fs_ax);
    g_cpu.fs_base = 0x1234ULL;
    g_cpu.gpr[EXEC_AX] = 0x0000;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0 && !g_cpu.seg_cache[EXEC_SEG_FS].valid);
    CHECK(g_cpu.fs_base == 0);
}

static void phase25_pm32_lss_lfs_lgs(void) {
    /* ADR-0326 D2: protected-mode 32-bit LSS/LFS/LGS (m16:32, 66 -> m16:16). */
    static const uint8_t lfs_eax[] = {0x0F, 0xB4, 0x03}; /* lfs eax, [ebx] */
    static const uint8_t lgs_eax[] = {0x0F, 0xB5, 0x03}; /* lgs eax, [ebx] */
    static const uint8_t lss_esp[] = {0x0F, 0xB2, 0x23}; /* lss esp, [ebx] */
    static const uint8_t lfs_eax16[] = {0x66, 0x0F, 0xB4, 0x03};
    static const uint8_t lfs_reg[] = {0x0F, 0xB4, 0xC0}; /* mod=3 */
    static const uint8_t lock_lfs[] = {0xF0, 0x0F, 0xB4, 0x03};
    static const uint8_t rep_lfs[] = {0xF3, 0x0F, 0xB4, 0x03};

    /* LFS eax, [ebx]: offset at [ebx], selector at [ebx+4] loaded into FS. */
    setup_pm32_flat(0x100, lfs_eax, sizeof lfs_eax);
    put_desc(g_mem, 0x1030, 0x12345000u, 0xFFFFF, 0x92, 0xC);
    g_cpu.gpr[EXEC_BX] = 0x7000;
    put_u32_le(g_mem, 0x7000, 0x12345678u);
    g_mem[0x7004] = 0x30;
    g_mem[0x7005] = 0x00;
    g_cpu.gpr[EXEC_AX] = 0xFFFFFFFFULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x12345678ULL);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x30 && g_cpu.seg_cache[EXEC_SEG_FS].valid);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].base == 0x12345000u);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].limit == 0xFFFFFFFFu);
    CHECK(g_cpu.ip == 0x103);

    /* LGS eax, [ebx]: selector 0x10 ring-0 data descriptor. */
    setup_pm32_flat(0x100, lgs_eax, sizeof lgs_eax);
    g_cpu.gpr[EXEC_BX] = 0x7000;
    put_u32_le(g_mem, 0x7000, 0xCAFEBABEu);
    g_mem[0x7004] = 0x10;
    g_mem[0x7005] = 0x00;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xCAFEBABEULL);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x10 && g_cpu.seg_cache[EXEC_SEG_GS].valid);

    /* LSS esp, [ebx]: loads SS (seg_cache[SS], seg[3]) and ESP. */
    setup_pm32_flat(0x100, lss_esp, sizeof lss_esp);
    g_cpu.gpr[EXEC_BX] = 0x7000;
    put_u32_le(g_mem, 0x7000, 0x00008000u);
    g_mem[0x7004] = 0x10;
    g_mem[0x7005] = 0x00;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x8000ULL);
    CHECK(g_cpu.seg[3] == 0x10 && g_cpu.seg_cache[EXEC_SEG_SS].sel == 0x10);
    CHECK(g_cpu.seg_cache[EXEC_SEG_SS].valid && g_cpu.seg_cache[EXEC_SEG_SS].base == 0);

    /* 66 prefix: 16-bit offset m16:16 form, upper EAX bits preserved. */
    setup_pm32_flat(0x100, lfs_eax16, sizeof lfs_eax16);
    put_desc(g_mem, 0x1030, 0x2000u, 0xFFFFF, 0x92, 0xC);
    g_cpu.gpr[EXEC_BX] = 0x7000;
    g_mem[0x7000] = 0xEF;
    g_mem[0x7001] = 0xBE;
    g_mem[0x7002] = 0x30;
    g_mem[0x7003] = 0x00;
    g_cpu.gpr[EXEC_AX] = 0xAAAA5555ULL;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_AX] == 0xAAAABEEFULL);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0x30);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].base == 0x2000u);

    /* System selector -> #GP(0x28) delivered through IDT; destination unchanged. */
    setup_pm32_flat(0x100, lfs_eax, sizeof lfs_eax);
    put_idt_gate32(g_mem, 0x2000, 13, 0x08, 0x0300, 0x8E);
    g_cpu.gpr[EXEC_BX] = 0x7000;
    put_u32_le(g_mem, 0x7000, 0xDEADBEEFu);
    g_mem[0x7004] = 0x28; /* TSS system descriptor */
    g_mem[0x7005] = 0x00;
    g_cpu.gpr[EXEC_AX] = 0x11111111ULL;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x0300 && g_cpu.last_error_code == 0x28u);
    CHECK(g_cpu.gpr[EXEC_AX] == 0x11111111ULL);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0);

    /* Default IDT: LFS with not-present selector falls back to #NP with rollback. */
    setup_pm32_flat(0x100, lfs_eax, sizeof lfs_eax);
    g_cpu.idtr.base = 0;
    g_cpu.idtr.limit = 0x03FFu;
    put_desc(g_mem, 0x1030, 0, 0xFFFFF, 0x12, 0xC); /* present=0 data */
    g_cpu.gpr[EXEC_BX] = 0x7000;
    put_u32_le(g_mem, 0x7000, 0xDEADBEEFu);
    g_mem[0x7004] = 0x30;
    g_mem[0x7005] = 0x00;
    g_cpu.gpr[EXEC_AX] = 0x22222222ULL;
    {
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_NP);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Default IDT: LSS with not-present descriptor falls back to #SS with rollback. */
    setup_pm32_flat(0x100, lss_esp, sizeof lss_esp);
    g_cpu.idtr.base = 0;
    g_cpu.idtr.limit = 0x03FFu;
    put_desc(g_mem, 0x1030, 0, 0x7FFF, 0x12, 0x4);
    g_cpu.gpr[EXEC_BX] = 0x7000;
    put_u32_le(g_mem, 0x7000, 0x8000u);
    g_mem[0x7004] = 0x30;
    g_mem[0x7005] = 0x00;
    {
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_SS);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Memory range failure on the offset read rolls back completely. */
    setup_pm32_flat(0x100, lfs_eax, sizeof lfs_eax);
    g_cpu.gpr[EXEC_BX] = EXEC_MEM_SIZE - 2u;
    g_cpu.gpr[EXEC_AX] = 0x33333333ULL;
    {
        ExecCpu before = g_cpu;
        CHECK(exec_step(&g_cpu) == EXEC_ERR_MEM_RANGE);
        CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
    }

    /* Rejections: mod=3, LOCK, REP, flat 32-bit non-PM (CR0.PE=0), 64-bit. */
    setup_pm32_flat(0x100, lfs_reg, sizeof lfs_reg);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_pm32_flat(0x100, lock_lfs, sizeof lock_lfs);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_pm32_flat(0x100, rep_lfs, sizeof rep_lfs);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(32, 0x100, g_mem, EXEC_MEM_SIZE, lfs_eax, sizeof lfs_eax);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lfs_eax, sizeof lfs_eax);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void phase25_seg_stack_64(void) {
    /* ADR-0326 D3: 64-bit PUSH/POP FS/GS execute; 64-bit segment PUSH/POP raise #UD. */
    static const uint8_t push_fs[] = {0x0F, 0xA0};
    static const uint8_t push_fs_o16[] = {0x66, 0x0F, 0xA0};
    static const uint8_t push_gs[] = {0x0F, 0xA8};
    static const uint8_t pop_fs[] = {0x0F, 0xA1};
    static const uint8_t pop_gs[] = {0x0F, 0xA9};
    static const uint8_t pop_gs_o16[] = {0x66, 0x0F, 0xA9};
    static const uint8_t lock_push_fs[] = {0xF0, 0x0F, 0xA0};
    static const uint8_t push_es[] = {0x06};
    static const uint8_t seg_stack_bad[] = {0x06, 0x07, 0x0E, 0x16, 0x17, 0x1E, 0x1F};

    /* 64-bit flat: PUSH FS/GS use 8-byte slots; 66 selects a 2-byte slot. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, push_fs, sizeof push_fs);
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x1234;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5FF8);
    CHECK(get_u64_le(g_mem, 0x5FF8) == 0x1234ULL);
    CHECK(g_cpu.ip == 0x102);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, push_fs_o16, sizeof push_fs_o16);
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.seg_cache[EXEC_SEG_FS].sel = 0x1234;
    g_mem[0x5FFC] = 0xAA;
    g_mem[0x5FFD] = 0xAA;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5FFE);
    CHECK(g_mem[0x5FFE] == 0x34 && g_mem[0x5FFF] == 0x12);
    CHECK(g_mem[0x5FFC] == 0xAA && g_mem[0x5FFD] == 0xAA);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, push_gs, sizeof push_gs);
    g_cpu.gpr[EXEC_SP] = 0x6000;
    g_cpu.seg_cache[EXEC_SEG_GS].sel = 0xABCD;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x5FF8);
    CHECK(get_u64_le(g_mem, 0x5FF8) == 0xABCDULL);

    /* 64-bit flat POP: low 16 bits of the slot become the selector. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, pop_gs, sizeof pop_gs);
    g_cpu.gpr[EXEC_SP] = 0x5FF8;
    put_u64_le(g_mem, 0x5FF8, 0x0000000000000010ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0010);

    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, pop_gs_o16, sizeof pop_gs_o16);
    g_cpu.gpr[EXEC_SP] = 0x5FFE;
    g_mem[0x5FFE] = 0x10;
    g_mem[0x5FFF] = 0x00;
    g_mem[0x6000] = 0xAA;
    g_mem[0x6001] = 0xAA;
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x0010);
    CHECK(g_mem[0x6000] == 0xAA && g_mem[0x6001] == 0xAA); /* 2-byte slot only */

    /* LM POP GS loads the descriptor and syncs gs_base from the cache base. */
    setup_lm64_flat(0x100, pop_gs, sizeof pop_gs);
    put_gdt_desc64(g_mem, 0x1000, 0x30, 0x12345000u, 0xFFFFFu, 0x92u, 0xCFu);
    g_cpu.gpr[EXEC_SP] = 0x5FF8;
    put_u64_le(g_mem, 0x5FF8, 0x30ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x30);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].base == 0x12345000u);
    CHECK(g_cpu.gs_base == 0x12345000ULL);

    /* LM POP FS with null selector marks the cache invalid and clears fs_base. */
    setup_lm64_flat(0x100, pop_fs, sizeof pop_fs);
    g_cpu.fs_base = 0x5000ULL;
    g_cpu.gpr[EXEC_SP] = 0x5FF8;
    put_u64_le(g_mem, 0x5FF8, 0ULL);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.seg_cache[EXEC_SEG_FS].sel == 0 && !g_cpu.seg_cache[EXEC_SEG_FS].valid);
    CHECK(g_cpu.fs_base == 0);

    /* LM POP GS system selector -> #GP(0x28) delivered; GS unchanged. */
    setup_lm64_flat(0x100, pop_gs, sizeof pop_gs);
    put_idt_gate64(g_mem, 0x2000, 13, 0x08, 0x500, 0, 0x8E);
    g_cpu.gpr[EXEC_SP] = 0x5FF8;
    put_u64_le(g_mem, 0x5FF8, 0x28ULL);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x500 && g_cpu.last_error_code == 0x28u);
    CHECK(g_cpu.seg_cache[EXEC_SEG_GS].sel == 0x10); /* fixture value, no partial load */

    /* 64-bit flat: invalid segment stack opcodes raise #UD with zero state change. */
    for (size_t i = 0; i < sizeof seg_stack_bad; i++) {
        uint8_t one[1];
        one[0] = seg_stack_bad[i];
        setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, one, sizeof one);
        g_cpu.gpr[EXEC_SP] = 0x6000;
        {
            ExecCpu before = g_cpu;
            CHECK(exec_step(&g_cpu) == EXEC_ERR_UD);
            CHECK(memcmp(&before, &g_cpu, sizeof before) == 0);
        }
    }

    /* LM with an IDT gate: #UD is delivered as vector 6 and returns EXEC_ERR_FAULT. */
    setup_lm64_flat(0x100, push_es, sizeof push_es);
    put_idt_gate64(g_mem, 0x2000, 6, 0x08, 0x600, 0, 0x8E);
    g_cpu.gpr[EXEC_SP] = 0x6000;
    CHECK(exec_step(&g_cpu) == EXEC_ERR_FAULT);
    CHECK(g_cpu.ip == 0x600);
    CHECK(g_cpu.last_error_code == 0);

    /* LOCK PUSH FS still rejected in 64-bit mode. */
    setup_flat_mem(64, 0x100, g_mem, EXEC_MEM_SIZE, lock_push_fs, sizeof lock_push_fs);
    CHECK(exec_step(&g_cpu) == EXEC_ERR_UNSUPPORTED);
}

static void run_tests(void) {
    nop_and_hlt();
    mov_immediates();
    mov_reg_mem_forms();
    modrm_disp_and_base();
    add_sub_cmp_flags();
    cmp_does_not_write_register();
    inc_dec_preserve_cf();
    jumps();
    stack_call_ret();
    failure_keeps_state();
    register_accessors();
    exec32_mov_add_flags();
    exec32_sib_and_disp32();
    exec64_rex_movabs_and_add();
    exec64_rex_r_and_sib();
    exec64_imm32_sign_extend();
    exec64_stack_width();
    unsupported_prefix_keeps_state();
    memory_and_flag_accessors();
    exec16_8bit_flags_ah();
    exec16_sub_overflow_and_mem_inc_dec();
    exec16_modrm_direct_and_indexed();
    exec64_and_32_shared_flag_semantics();
    prefix_and_width_semantics();
    exec_8bit_store_writes_one_byte();
    exec_init_mem_configurable_flat();
    profile_gating_and_ud_rollback();
    cpuid_leaves_per_profile();
    segmented_translation_and_a20();
    port_io_hooks_and_rejection();
    traps_ivt_and_flags();
    irq_injection_and_halted_and_counters();
    phase4_alu_logic_test_not_neg();
    phase4_alu_shifts();
    phase4_alu_lea_and_group1();
    phase4_flags_into_and_segments();
    phase4_real_mode_ud_delivery();
    phase5_arithmetic_flags_and_divide();
    phase5_rotates();
    phase5_strings_rep_and_df();
    phase5_loops_and_ret_imm();
    phase6_baseline_extras();
    phase6_186_386_forms();
    phase6_profile_gating();
    phase7_conditions();
    phase7_bitops();
    phase7_exchange();
    phase7_profile_gating();
    phase8_lock();
    phase8_cmpxchg();
    phase8_rdrand();
    phase8_profile_gating();
    phase9_timing();
    phase9_system();
    phase9_fxsr();
    phase9_profile_gating();
    phase10_0fae();
    phase10_bitmanip();
    phase10_movbe();
    phase10_profile_gating();
    phase11_cache_hints();
    phase11_crc32();
    phase11_adx();
    phase11_profile_gating();
    phase12_hints();
    phase12_rdpid();
    phase12_prefetch();
    phase12_profile_gating();
    phase13_multibyte_nop();
    phase13_cldemote_prefetch();
    phase13_wait();
    phase13_profile_gating();
    phase14_vex3_bmi1_32();
    phase14_vex3_bmi1_64();
    phase14_vex3_rejections();
    phase14_profile_gating();
    phase15_bmi2_32();
    phase15_bmi2_64();
    phase15_bmi2_rejections();
    phase15_profile_gating();
    phase16_fsgsbase_64();
    phase16_fsgs_overrides_64();
    phase16_rejections();
    phase16_profile_gating();
    phase17_indirect_call_jmp();
    phase17_push_pop_rm();
    phase17_movsxd();
    phase17_rejections();
    phase18_addr67_modrm();
    phase18_addr67_non_modrm();
    phase18_addr67_cpu_gate();
    phase19_far_direct();
    phase19_far_indirect();
    phase19_far_ret();
    phase19_far_rejections();
    phase20_lds_les();
    phase20_ins_outs();
    phase21_daa_das();
    phase21_aaa_aas();
    phase21_aam_aad();
    phase21_bcd_rejections();
    phase22_group1_82();
    phase22_bound();
    phase22_int1();
    phase22_lss();
    phase23_jcc_rel16();
    phase23_movnti();
    phase23_ud0_ud1();
    phase24_shld_shrd();
    phase24_lfs_lgs();
    phase24_push_pop_fs_gs();
    phase24_fs_gs_prefix();
    phase25_mov_sreg_fsgs_width();
    phase25_pm32_lss_lfs_lgs();
    phase25_seg_stack_64();
    m2a_pm_cr_gdtr_idtr();
    m2a_pm_seg_cache_and_limits();
    m2a_pm_lldt_ltr_smsw_lmsw();
    m2a_pm_rollback();
    m2b_idt_int_and_iretd_same_ring();
    m2b_idt_exc_error_code_and_gp();
    m2b_tss_ring3_to_ring0_and_iretd();
    m2b_double_and_triple_fault();
    m2b_far_jmp_call_ret_privilege();
    m2b_real_mode_regression();
    m3_page32_4k_and_pse_4m();
    m3_page32_pae_2m_and_4k();
    m3_page64_4level_1g_2m_4k();
    m3_page_fault_cr2_and_err_code();
    m3_page_ad_rollback_and_invlpg();
    m3_paging_disabled_regression();
    m4_efer_lma_and_msr_rw();
    m4_canonical_address_check();
    m4_idt64_ist_and_iretq();
    m4_swapgs_syscall_sysret();
    m4_sysenter_sysexit();
    m4_pushfq_popfq_cpl_masking();
    exec_moffs_a0_a3();
    exec_reg8_preserve_upper();
    exec_pop_sp();
    exec_cmovcc_false_zero_extend();
    exec_xadd_self_alias();
    exec_rol_ror_mod();
    exec32_sp_and_ea_wrap();
}

TEST_MAIN()
