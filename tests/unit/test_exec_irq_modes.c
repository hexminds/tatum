/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Unit tests for exec_inject_irq in 32-bit protected mode and 64-bit long
 * mode (TC-564 / ADR-0324 M2/M4/M5). Expected values are hand-derived from
 * Intel SDM Vol. 3 Ch. 6 (gate frames, IF semantics, DPL bypass for hardware
 * interrupts) and the M2b/M4 delivery implementations. Zero global state
 * beyond the file-local fixtures, zero malloc, zero wall-clock access. */

#include "test.h"

#include "exec.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define MEM_SIZE 0x10000u

static uint8_t g_mem[MEM_SIZE];
static ExecCpu g_cpu;

/* ---- helpers (mirroring test_exec.c fixtures) ---- */

static void put_u32_le(uint8_t *mem, uint64_t addr, uint32_t val) {
    mem[addr + 0] = (uint8_t)(val & 0xFFu);
    mem[addr + 1] = (uint8_t)((val >> 8) & 0xFFu);
    mem[addr + 2] = (uint8_t)((val >> 16) & 0xFFu);
    mem[addr + 3] = (uint8_t)((val >> 24) & 0xFFu);
}

static uint32_t get_u32_le(const uint8_t *mem, uint64_t addr) {
    return (uint32_t)mem[addr] | ((uint32_t)mem[addr + 1] << 8) | ((uint32_t)mem[addr + 2] << 16) |
           ((uint32_t)mem[addr + 3] << 24);
}

static void put_u64_le(uint8_t *mem, uint64_t addr, uint64_t val) {
    put_u32_le(mem, addr, (uint32_t)val);
    put_u32_le(mem, addr + 4u, (uint32_t)(val >> 32));
}

static uint64_t get_u64_le(const uint8_t *mem, uint64_t addr) {
    return (uint64_t)get_u32_le(mem, addr) | ((uint64_t)get_u32_le(mem, addr + 4u) << 32);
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
    mem[addr + 7] = (uint8_t)(base >> 24);
}

static void put_idt_gate32(uint8_t *mem, uint64_t idt_base, int vec, uint16_t sel, uint32_t off,
                           uint8_t type_attr) {
    const uint64_t a = idt_base + (uint64_t)(unsigned)vec * 8u;
    put_u32_le(mem, a, ((uint32_t)sel << 16) | (off & 0xFFFFu));
    put_u32_le(mem, a + 4u, ((uint32_t)type_attr << 8) | ((off >> 16) & 0xFFFFu));
}

static void put_idt_gate64(uint8_t *mem, uint64_t idt_base, int vec, uint16_t sel, uint64_t off,
                           uint8_t ist, uint8_t type_attr) {
    const uint64_t a = idt_base + (uint64_t)(unsigned)vec * 16u;
    const uint64_t lo = (off & 0xFFFFULL) | ((uint64_t)sel << 16) | ((uint64_t)(ist & 7u) << 32) |
                        ((uint64_t)type_attr << 40) | (((off >> 16) & 0xFFFFULL) << 48);
    const uint64_t hi = (off >> 32) & 0xFFFFFFFFULL;
    put_u64_le(mem, a, lo);
    put_u64_le(mem, a + 8u, hi);
}

/* PM32 flat setup: ring-0 code/data at 0x08/0x10, ring-3 at 0x18/0x20,
 * 32-bit TSS at 0x28 (base 0x5000), IDTR base 0x2000. */
static void setup_pm32(uint32_t eip) {
    memset(g_mem, 0, sizeof g_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    CHECK(exec_init_mem(&g_cpu, 32, eip, g_mem, sizeof g_mem));
    g_cpu.image_start = 0x100; /* whitelisted window covers handlers 0x300..0x8FF */
    g_cpu.image_len = 0x800;
    g_cpu.cr[0] = 1u; /* PE=1 */
    g_cpu.gdtr.base = 0x1000;
    g_cpu.gdtr.limit = 0x0037;
    g_cpu.idtr.base = 0x2000;
    g_cpu.idtr.limit = 0x07FF;
    put_desc(g_mem, 0x1008, 0, 0xFFFFF, 0x9A, 0xC);
    put_desc(g_mem, 0x1010, 0, 0xFFFFF, 0x92, 0xC);
    put_desc(g_mem, 0x1018, 0, 0xFFFFF, 0xFA, 0xC);
    put_desc(g_mem, 0x1020, 0, 0xFFFFF, 0xF2, 0xC);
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

static void setup_lm64(uint64_t rip) {
    memset(g_mem, 0, sizeof g_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    CHECK(exec_init_mem(&g_cpu, 64, rip, g_mem, sizeof g_mem));
    g_cpu.image_start = 0x100; /* whitelisted window covers the 0x400 handler */
    g_cpu.image_len = 0x800;
    /* GDT 0x1000: 0x08 kernel code64, 0x10 kernel data; TSS64 0x28 @0x3000. */
    put_u64_le(g_mem, 0x1008, 0x00209A0000000000ULL | (0xFFFFFULL << 48) | 0xFFFFu);
    put_u64_le(g_mem, 0x1010, 0x00CF920000000000ULL | (0xFFFFFULL << 48) | 0xFFFFu);
    /* 16-byte TSS64 descriptor at 0x1028: base 0x3000, limit 0x67, access 0x89. */
    put_u64_le(g_mem, 0x1028, 0x0000890000000000ULL | (0x3000ULL << 16) | 0x67u);
    put_u64_le(g_mem, 0x1030, 0);
    /* Identity 1 GiB paging: PML4=0x8000, PDPT=0x9000. */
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

static void set_if(bool on) {
    if (on) {
        g_cpu.flags |= (1ULL << EXEC_F_IF);
    } else {
        g_cpu.flags &= ~(1ULL << EXEC_F_IF);
    }
}

/* ---- 1. PM32 interrupt gate: frame push, IF clearing, HLT wake ---- */

static void test_pm32_interrupt_gate(void) {
    setup_pm32(0x100);
    g_mem[0x300] = 0xCF; /* iretd */
    put_idt_gate32(g_mem, 0x2000, 0x30, 0x08, 0x0300, 0x8E);
    set_if(true);

    CHECK(exec_inject_irq(&g_cpu, 0x30) == 0);
    CHECK(g_cpu.ip == 0x0300);
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) == 0); /* interrupt gate cleared IF */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 - 12);
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0x100u);                      /* return EIP */
    CHECK(get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 4) == 0x08u);                   /* CS */
    CHECK((get_u32_le(g_mem, g_cpu.gpr[EXEC_SP] + 8) & (1u << EXEC_F_IF)) != 0); /* saved IF */
    CHECK(exec_insn_count(&g_cpu) == 0);
    CHECK(exec_cycle_count(&g_cpu) == 0);

    /* IRET to 0x100, then a second injection re-delivers. */
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.ip == 0x100);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
    set_if(true);
    CHECK(exec_inject_irq(&g_cpu, 0x30) == 0);
    CHECK(g_cpu.ip == 0x0300);
}

/* ---- 2. PM32 trap gate preserves IF ---- */

static void test_pm32_trap_gate(void) {
    setup_pm32(0x100);
    g_mem[0x400] = 0xF4; /* hlt (handler stays for inspection) */
    put_idt_gate32(g_mem, 0x2000, 0x31, 0x08, 0x0400, 0x8F);
    set_if(true);

    CHECK(exec_inject_irq(&g_cpu, 0x31) == 0);
    CHECK(g_cpu.ip == 0x0400);
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) != 0); /* trap gate preserves IF */
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000 - 12);
}

/* ---- 3. Masked injection: IF=0 -> EXEC_ERR_IRQ_MASKED, zero state change ---- */

static void test_pm32_masked(void) {
    setup_pm32(0x100);
    put_idt_gate32(g_mem, 0x2000, 0x30, 0x08, 0x0300, 0x8E);
    set_if(false);
    const uint64_t save_ip = g_cpu.ip;
    const uint64_t save_sp = g_cpu.gpr[EXEC_SP];
    const uint64_t save_flags = g_cpu.flags;

    CHECK(exec_inject_irq(&g_cpu, 0x30) == EXEC_ERR_IRQ_MASKED);
    CHECK(g_cpu.ip == save_ip);
    CHECK(g_cpu.gpr[EXEC_SP] == save_sp);
    CHECK(g_cpu.flags == save_flags);
}

/* ---- 4. Absent gate escalates: not-present primary AND #DF gates -> triple fault ---- */

static void test_absent_gate_triple_fault(void) {
    setup_pm32(0x100);
    /* No gates programmed: IDT entries are all not-present. Delivery of the
     * requested vector fails, the #DF escalation fails too -> triple fault. */
    set_if(true);

    CHECK(exec_inject_irq(&g_cpu, 0x30) == EXEC_ERR_TRIPLE_FAULT);
    CHECK(g_cpu.halted); /* terminal architectural state */
}

/* ---- 5. PM32 ring3 -> ring0 through the 32-bit TSS stack switch ---- */

static void test_pm32_ring3_tss_switch(void) {
    setup_pm32(0x100);
    g_mem[0x300] = 0xCF; /* iretd */
    put_idt_gate32(g_mem, 0x2000, 0x30, 0x08, 0x0300, 0x8E);
    /* TSS32 at 0x5000: ESP0 (offset 4), SS0 (offset 8). */
    put_u32_le(g_mem, 0x5004, 0x7000u);
    put_u32_le(g_mem, 0x5008, 0x10u);
    /* Drop to ring 3. */
    g_cpu.seg[0] = 0x18;
    g_cpu.seg[1] = 0x20;
    g_cpu.seg[2] = 0x20;
    g_cpu.seg[3] = 0x20;
    g_cpu.seg_cache[EXEC_SEG_CS] = (ExecSegCache){0x18, 0xFFFFFFFFu, 0, 0xC0FAu, true};
    g_cpu.seg_cache[EXEC_SEG_DS] = (ExecSegCache){0x20, 0xFFFFFFFFu, 0, 0xC0F2u, true};
    g_cpu.seg_cache[EXEC_SEG_SS] = (ExecSegCache){0x20, 0xFFFFFFFFu, 0, 0xC0F2u, true};
    g_cpu.cpl = 3;
    g_cpu.tr.valid = true;
    g_cpu.tr.base = 0x5000;
    g_cpu.tr.limit = 0x67;
    set_if(true);

    CHECK(exec_inject_irq(&g_cpu, 0x30) == 0);
    CHECK(g_cpu.ip == 0x0300);
    CHECK(g_cpu.cpl == 0);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x7000u - 20u);
    CHECK(g_cpu.seg[3] == 0x10);
    /* Ring-3 frame (20 bytes below the new stack top): EIP/CS/EFLAGS/ESP/SS. */
    CHECK(get_u32_le(g_mem, 0x7000u - 20u) == 0x100u); /* EIP */
    CHECK(get_u32_le(g_mem, 0x7000u - 16u) == 0x18u);  /* old CS (ring 3) */
    CHECK(get_u32_le(g_mem, 0x7000u - 12u) != 0);      /* EFLAGS saved */
    CHECK(get_u32_le(g_mem, 0x7000u - 8u) == 0x6000u); /* ESP */
    CHECK(get_u32_le(g_mem, 0x7000u - 4u) == 0x20u);   /* SS */
}

/* ---- 6. LM64 interrupt gate: 5-qword frame, RSP alignment, IF clear ---- */

static void test_lm64_interrupt_gate(void) {
    setup_lm64(0x100);
    g_mem[0x400] = 0x48;
    g_mem[0x401] = 0xCF; /* iretq */
    put_idt_gate64(g_mem, 0x2000, 0x40, 0x08, 0x0400, 0, 0x8E);
    set_if(true);

    CHECK(exec_inject_irq(&g_cpu, 0x40) == 0);
    CHECK(g_cpu.ip == 0x0400);
    CHECK((g_cpu.flags & (1ULL << EXEC_F_IF)) == 0);
    CHECK(g_cpu.gpr[EXEC_SP] == ((0x6000u & ~0xFULL) - 40u));   /* aligned base - 5 qwords */
    CHECK(get_u64_le(g_mem, g_cpu.gpr[EXEC_SP]) == 0x100u);     /* RIP */
    CHECK(get_u64_le(g_mem, g_cpu.gpr[EXEC_SP] + 8u) == 0x08u); /* CS */
    CHECK((get_u64_le(g_mem, g_cpu.gpr[EXEC_SP] + 16u) & (1ULL << EXEC_F_IF)) != 0);
    CHECK(get_u64_le(g_mem, g_cpu.gpr[EXEC_SP] + 24u) == 0x6000u); /* RSP */
    CHECK(get_u64_le(g_mem, g_cpu.gpr[EXEC_SP] + 32u) == 0x10u);   /* SS */

    CHECK(exec_step(&g_cpu) == EXEC_OK); /* iretq */
    CHECK(g_cpu.ip == 0x100);
    CHECK(g_cpu.gpr[EXEC_SP] == 0x6000);
}

/* ---- 7. LM64 IST stack switch ---- */

static void test_lm64_ist(void) {
    setup_lm64(0x100);
    g_mem[0x400] = 0xF4;                                        /* hlt */
    put_idt_gate64(g_mem, 0x2000, 0x40, 0x08, 0x0400, 1, 0x8E); /* IST1 */
    /* TSS64 at 0x3000: IST1 at offset 0x24. */
    put_u64_le(g_mem, 0x3024, 0x8000u);
    g_cpu.tr.valid = true;
    g_cpu.tr.base = 0x3000;
    g_cpu.tr.limit = 0x67;
    set_if(true);

    CHECK(exec_inject_irq(&g_cpu, 0x40) == 0);
    CHECK(g_cpu.ip == 0x0400);
    CHECK(g_cpu.gpr[EXEC_SP] == ((0x8000u & ~0xFULL) - 40u)); /* IST1 aligned base - 5 qwords */
}

/* ---- 8. #DF escalation: primary gate bad, DF gate good -> EXEC_OK-equivalent ---- */

static void test_df_escalation(void) {
    setup_pm32(0x100);
    g_mem[0x800] = 0xCF;                                  /* iretd */
    put_idt_gate32(g_mem, 0x2000, 8, 0x08, 0x0800, 0x8E); /* #DF gate present */
    set_if(true);

    /* Vector 0x30 has a not-present gate: delivery escalates to #DF, which
     * succeeds -> the #DF frame is entered; API reports success. */
    CHECK(exec_inject_irq(&g_cpu, 0x30) == 0);
    CHECK(g_cpu.ip == 0x0800);
    CHECK(g_cpu.cpl == 0);
}

/* ---- 9. HLT wake and rejections ---- */

static void test_wake_and_rejects(void) {
    /* HLT wake in PM32. */
    setup_pm32(0x100);
    g_mem[0x100] = 0xF4; /* hlt */
    put_idt_gate32(g_mem, 0x2000, 0x30, 0x08, 0x0300, 0x8E);
    CHECK(exec_step(&g_cpu) == EXEC_OK);
    CHECK(g_cpu.halted);
    set_if(true);
    CHECK(exec_inject_irq(&g_cpu, 0x30) == 0);
    CHECK(!g_cpu.halted);

    /* Vector range. */
    CHECK(exec_inject_irq(&g_cpu, -1) == -1);
    CHECK(exec_inject_irq(&g_cpu, 256) == -1);
    CHECK(exec_inject_irq(NULL, 0x30) == -1);

    /* Non-PM flat modes keep the legacy rejection with zero state change. */
    memset(g_mem, 0, sizeof g_mem);
    memset(&g_cpu, 0, sizeof g_cpu);
    CHECK(exec_init_mem(&g_cpu, 32, 0x100, g_mem, sizeof g_mem));
    g_cpu.cr[0] = 0; /* PE=0: flat 32-bit, not PM */
    set_if(true);
    const uint64_t save_ip = g_cpu.ip;
    CHECK(exec_inject_irq(&g_cpu, 0x30) == -1);
    CHECK(g_cpu.ip == save_ip);
    CHECK(!g_cpu.halted);
}

int main(void) {
    test_pm32_interrupt_gate();
    test_pm32_trap_gate();
    test_pm32_masked();
    test_absent_gate_triple_fault();
    test_pm32_ring3_tss_switch();
    test_lm64_interrupt_gate();
    test_lm64_ist();
    test_df_escalation();
    test_wake_and_rejects();

    printf("%d checks, %d failed\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
