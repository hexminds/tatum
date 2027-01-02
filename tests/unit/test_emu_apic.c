/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Unit tests for the clean-room xAPIC Local APIC device and ExecCpu MMIO
 * routing (TC-562 / ADR-0324 M5 optional). Expected values are derived by
 * hand from Intel SDM Vol. 3 Ch. 12. Zero global state, zero malloc, zero
 * host wall-clock access. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "emu/emu_apic_local.h"
#include "emu/emu_bus.h"
#include "exec.h"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        g_checks++;                                                                                \
        if (!(cond)) {                                                                             \
            g_fails++;                                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                        \
        }                                                                                          \
    } while (0)

/* ---- helper: read/write an APIC dword register through the bus ---- */

static uint32_t apic_reg(EmuBus *bus, uint64_t base, uint32_t off) {
    return emu_bus_mmio_read(bus, base + off, 4);
}

static void apic_reg_write(EmuBus *bus, uint64_t base, uint32_t off, uint32_t v) {
    emu_bus_mmio_write(bus, base + off, 4, v);
}

/* ---- 1. register layout, stride, and read/write round-trips ---- */

static void test_register_layout(void) {
    EmuBus bus;
    EmuApicLocal apic;
    const uint64_t base = 0xFEE00000ULL;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x01);
    CHECK(emu_apic_local_register(&apic, &bus, base));

    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_ID) == (0x01u << 24));
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_VERSION) == EMU_APIC_VERSION_REG);

    /* Reset defaults: LVT entries masked, SVR disabled with spurious 0xFF. */
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_SVR) == 0xFFu);
    for (uint32_t i = 0; i < EMU_APIC_LVT_COUNT; i++) {
        CHECK(apic_reg(&bus, base, 0x320u + i * 0x10u) == 0x10000u);
    }
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TPR) == 0);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_PPR) == 0);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_ICR) == 0);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 0);

    /* 16-byte stride: ISR0/IRR0 live at 0x100/0x200, ISR7/IRR7 at 0x170/0x270. */
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_ISR_BASE + 7u * 0x10u) == 0);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_IRR_BASE + 7u * 0x10u) == 0);

    /* Writable registers round-trip. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_TPR, 0x20);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TPR) == 0x20);
    apic_reg_write(&bus, base, EMU_APIC_OFF_LDR, 0x01000000u);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_LDR) == 0x01000000u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_LVT_TIMER, 0x20040u); /* vector 0x40, periodic */
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_LVT_TIMER) == 0x20040u);

    /* Open-bus offsets inside the page read as open bus (0xFFFFFFFF after mask),
     * and the device ignores writes there. */
    CHECK(apic_reg(&bus, base, 0x010u) == 0xFFFFFFFFu);
}

/* ---- 2. enable gating ---- */

static void test_enable_gating(void) {
    EmuBus bus;
    EmuApicLocal apic;
    const uint64_t base = 0xFEE00000ULL;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x01);
    emu_apic_local_register(&apic, &bus, base);

    /* Disabled by reset: raised vectors sit nowhere deliverable, ack fails. */
    emu_apic_local_raise(&apic, 0x30);
    CHECK(!emu_apic_local_has_pending(&apic));
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Enable via SVR bit 8. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_SVR, 0x1FFu);
    emu_apic_local_raise(&apic, 0x30);
    CHECK(emu_apic_local_has_pending(&apic));
    CHECK(emu_apic_local_ack(&apic) == 0x30);

    /* Disable again: ack fails even with a fresh raise. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_SVR, 0xFFu);
    emu_apic_local_raise(&apic, 0x31);
    CHECK(emu_apic_local_ack(&apic) == -1);
}

/* ---- 3. TPR/PPR priority filtering ---- */

static void test_priority_filter(void) {
    EmuBus bus;
    EmuApicLocal apic;
    const uint64_t base = 0xFEE00000ULL;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x01);
    emu_apic_local_register(&apic, &bus, base);
    apic_reg_write(&bus, base, EMU_APIC_OFF_SVR, 0x1FFu);

    emu_apic_local_raise(&apic, 0x30);
    apic_reg_write(&bus, base, EMU_APIC_OFF_TPR, 0x30);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_PPR) == 0x30);
    CHECK(emu_apic_local_ack(&apic) == -1); /* class 3 <= PPR class 3 */

    apic_reg_write(&bus, base, EMU_APIC_OFF_TPR, 0x20);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_PPR) == 0x20);
    CHECK(emu_apic_local_ack(&apic) == 0x30); /* class 3 > PPR class 2 */
}

/* ---- 4. ISR/EOI behavior ---- */

static void test_isr_eoi(void) {
    EmuBus bus;
    EmuApicLocal apic;
    const uint64_t base = 0xFEE00000ULL;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x01);
    emu_apic_local_register(&apic, &bus, base);
    apic_reg_write(&bus, base, EMU_APIC_OFF_SVR, 0x1FFu);

    emu_apic_local_raise(&apic, 0x30);
    emu_apic_local_raise(&apic, 0x50);
    CHECK(emu_apic_local_ack(&apic) == 0x50); /* highest priority first */
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_ISR_BASE + 2u * 0x10u) == (1u << 16));
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_IRR_BASE + 2u * 0x10u) == 0);

    /* While 0x50 is in service, lower/equal priority is correctly masked (PPR). */
    CHECK(emu_apic_local_ack(&apic) == -1);
    apic_reg_write(&bus, base, EMU_APIC_OFF_EOI, 0); /* retire 0x50 */
    CHECK(emu_apic_local_ack(&apic) == 0x30);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_ISR_BASE + 1u * 0x10u) == (1u << 16));

    /* EOI clears the highest-priority in-service bit (now 0x30). */
    apic_reg_write(&bus, base, EMU_APIC_OFF_EOI, 0);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_ISR_BASE + 1u * 0x10u) == 0);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_ISR_BASE + 2u * 0x10u) == 0);
}

/* ---- 5. ICR self-IPI delivery modes ---- */

static void test_icr_self_ipi(void) {
    EmuBus bus;
    EmuApicLocal apic;
    const uint64_t base = 0xFEE00000ULL;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x01);
    emu_apic_local_register(&apic, &bus, base);
    apic_reg_write(&bus, base, EMU_APIC_OFF_SVR, 0x1FFu);

    /* Destination shorthand self (01 = 0x40000), fixed mode, level assert,
     * vector 0x41; EOI afterwards (real handler semantics). */
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_HIGH, 0);
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_LOW, 0x00040000u | 0x4000u | 0x41u);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_IRR_BASE + 2u * 0x10u) == (1u << 1));
    CHECK(emu_apic_local_ack(&apic) == 0x41);
    apic_reg_write(&bus, base, EMU_APIC_OFF_EOI, 0);

    /* Destination field mode (00): destination ID in ICR high must match ours. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_HIGH, 0x01000000u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_LOW, 0x00004000u | 0x42u);
    CHECK(emu_apic_local_ack(&apic) == 0x42);
    apic_reg_write(&bus, base, EMU_APIC_OFF_EOI, 0);

    /* Mismatched destination: ignored. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_HIGH, 0x02000000u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_LOW, 0x00004000u | 0x43u);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* All-excluding-self (11 = 0xC0000) with a single core: nobody to deliver. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_HIGH, 0);
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_LOW, 0x000C0000u | 0x44u);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* De-assert level (bit 14 = 0): ignored. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_HIGH, 0x01000000u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_LOW, 0x45u);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Level-triggered ICR write records the TMR bit and delivers. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_ICR_LOW, 0x0000C000u | 0x46u);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TMR_BASE + 2u * 0x10u) == (1u << 6));
    CHECK(emu_apic_local_ack(&apic) == 0x46);
}

/* ---- 6. APIC timer: divide, decrement, periodic reload, LVT vector ---- */

static void test_timer(void) {
    EmuBus bus;
    EmuApicLocal apic;
    const uint64_t base = 0xFEE00000ULL;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x01);
    emu_apic_local_register(&apic, &bus, base);
    apic_reg_write(&bus, base, EMU_APIC_OFF_SVR, 0x1FFu);

    /* DCR 0b0011 = divide by 16. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_TIMER_DCR, 0x3u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_TIMER_ICR, 10u);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 10u);

    emu_bus_tick(&bus, 8);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 10u); /* 8 < 16: no decrement */
    emu_bus_tick(&bus, 8);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 9u);

    /* Run down to zero with the LVT masked (reset default): no vector raised. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_TIMER_ICR, 1u);
    emu_bus_tick(&bus, 16);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 0u);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* One-shot, unmasked vector 0x40: expiry raises the vector once. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_LVT_TIMER, 0x40u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_TIMER_ICR, 2u);
    emu_bus_tick(&bus, 32);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 0u);
    CHECK(emu_apic_local_ack(&apic) == 0x40);
    apic_reg_write(&bus, base, EMU_APIC_OFF_EOI, 0); /* clear ISR: re-arm priority */
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Periodic (bit 17): expiry reloads the initial count and raises again. */
    apic_reg_write(&bus, base, EMU_APIC_OFF_LVT_TIMER, 0x20040u);
    apic_reg_write(&bus, base, EMU_APIC_OFF_TIMER_ICR, 2u);
    emu_bus_tick(&bus, 32);
    CHECK(apic_reg(&bus, base, EMU_APIC_OFF_TIMER_CCR) == 2u); /* reloaded */
    CHECK(emu_apic_local_ack(&apic) == 0x40);
}

/* ---- 7. ExecCpu MMIO routing end-to-end (32-bit flat guest) ---- */

static void test_mmio_routing(void) {
    static uint8_t mem[1u << 20];
    static const uint8_t code[] = {
        0x8B, 0x05, 0x20, 0x00, 0xE0, 0xFE, /* mov eax, [0xFEE00020] (APIC ID) */
        0xC3,                               /* ret (halt marker) */
    };
    EmuBus bus;
    EmuApicLocal apic;
    ExecCpu cpu;

    emu_bus_init(&bus);
    emu_apic_local_init(&apic, 0x07);
    emu_apic_local_register(&apic, &bus, 0xFEE00000ULL);
    memset(mem, 0, sizeof(mem));
    exec_init_mem(&cpu, 32, 0x1000, mem, sizeof(mem)); /* flat 32-bit, no 64 KiB wrap */
    exec_load_image(&cpu, code, sizeof(code));
    emu_bus_attach_mmio(&cpu, &bus);

    ExecResult r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    CHECK(exec_reg_get(&cpu, 0, 0) == (0x07u << 24));

    /* Miss address falls back to ordinary memory (zero-filled, inside RAM). */
    static const uint8_t code2[] = {
        0xA1, 0x00, 0x00, 0x08, 0x00, /* mov eax, [0x00080000] (not MMIO -> plain RAM) */
        0xC3,
    };
    exec_init_mem(&cpu, 32, 0x1000, mem, sizeof(mem));
    exec_load_image(&cpu, code2, sizeof(code2));
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    CHECK(exec_reg_get(&cpu, 0, 0) == 0);

    /* Guest store routed to the APIC: TPR written via MMIO. */
    static const uint8_t code3[] = {
        0xC7, 0x05, 0x80, 0x00, 0xE0,
        0xFE, 0x30, 0x00, 0x00, 0x00, /* mov dword [0xFEE00080], 0x30 */
        0xC3,
    };
    exec_init_mem(&cpu, 32, 0x1000, mem, sizeof(mem));
    exec_load_image(&cpu, code3, sizeof(code3));
    emu_bus_attach_mmio(&cpu, &bus); /* exec_init_mem clears CPU state incl. callbacks */
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    CHECK(apic_reg(&bus, 0xFEE00000ULL, EMU_APIC_OFF_TPR) == 0x30u);

    /* Clearing the attachment restores plain memory behavior. */
    emu_bus_attach_mmio(&cpu, NULL);
    static const uint8_t code4[] = {
        0xC7, 0x05, 0x00, 0x00, 0x09, 0x00, 0x55, 0x00, 0x00, 0x00, /* mov dword [0x90000], 0x55 */
        0x8B, 0x05, 0x00, 0x00, 0x09, 0x00,                         /* mov eax, [0x90000] */
        0xC3,
    };
    exec_init_mem(&cpu, 32, 0x1000, mem, sizeof(mem));
    exec_load_image(&cpu, code4, sizeof(code4));
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    CHECK(exec_reg_get(&cpu, 0, 0) == 0x55u); /* plain RAM, not the APIC register */
}

int main(void) {
    test_register_layout();
    test_enable_gating();
    test_priority_filter();
    test_isr_eoi();
    test_icr_self_ipi();
    test_timer();
    test_mmio_routing();

    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
