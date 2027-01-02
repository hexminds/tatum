/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room xAPIC-mode Local APIC (ADR-0324 M5 optional / TC-562).
 *
 * Register set and semantics follow Intel SDM Vol. 3 Ch. 12 (manual
 * derivation, no code copied from any emulator): 16-byte (128-bit) register
 * stride inside a caller-mapped 4 KiB MMIO page (default base 0xFEE00000).
 * Deterministic: timer advances only via emu_bus_tick cycles (INV-05/INV-08).
 * Delivery follows the M5a device convention: this device only records
 * pending vectors in IRR (filtered by TPR) and returns the highest-priority
 * deliverable vector from emu_apic_local_ack(); the host injects it (device
 * code never touches ExecCpu). MSR 0x1B (IA32_APIC_BASE) exists on the CPU
 * side (src/exec_lm.c); mapping the MMIO range is the caller's job via
 * emu_bus_register_mmio(). */
#ifndef TATUM_EMU_APIC_LOCAL_H
#define TATUM_EMU_APIC_LOCAL_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_bus.h"

#define EMU_APIC_PAGE_SIZE 0x1000u
#define EMU_APIC_VERSION_REG                                                                       \
    0x50014u /* ver 0x14, max LVT entry 5, family 0 (clean-room choice)                            \
              */

/* Register offsets (dword-aligned, 16-byte stride). */
#define EMU_APIC_OFF_ID 0x020u
#define EMU_APIC_OFF_VERSION 0x030u
#define EMU_APIC_OFF_TPR 0x080u
#define EMU_APIC_OFF_PPR 0x0A0u
#define EMU_APIC_OFF_EOI 0x0B0u
#define EMU_APIC_OFF_LDR 0x0D0u
#define EMU_APIC_OFF_DFR 0x0E0u
#define EMU_APIC_OFF_SVR 0x0F0u
#define EMU_APIC_OFF_ISR_BASE 0x100u /* ISR[i] at 0x100 + i*0x10, i = 0..7 */
#define EMU_APIC_OFF_TMR_BASE 0x180u /* TMR[i] at 0x180 + i*0x10, i = 0..7 */
#define EMU_APIC_OFF_IRR_BASE 0x200u /* IRR[i] at 0x200 + i*0x10, i = 0..7 */
#define EMU_APIC_OFF_ESR 0x280u
#define EMU_APIC_OFF_ICR_LOW 0x300u
#define EMU_APIC_OFF_ICR_HIGH 0x310u
#define EMU_APIC_OFF_LVT_TIMER 0x320u
#define EMU_APIC_OFF_LVT_THERMAL 0x330u
#define EMU_APIC_OFF_LVT_PERF 0x340u
#define EMU_APIC_OFF_LVT_LINT0 0x350u
#define EMU_APIC_OFF_LVT_LINT1 0x360u
#define EMU_APIC_OFF_LVT_ERROR 0x370u
#define EMU_APIC_OFF_TIMER_ICR 0x380u /* initial count */
#define EMU_APIC_OFF_TIMER_CCR 0x390u /* current count */
#define EMU_APIC_OFF_TIMER_DCR 0x3E0u /* divide configuration */

#define EMU_APIC_LVT_COUNT 6u /* timer, thermal, perf, LINT0, LINT1, error */

typedef struct EmuApicLocal {
    uint32_t id;
    uint32_t tpr;
    uint32_t ppr;
    uint32_t ldr;
    uint32_t dfr;
    uint32_t svr; /* bit 8 = APIC enable, bits 0..7 = spurious vector */
    uint32_t isr[8];
    uint32_t tmr[8];
    uint32_t irr[8];
    uint32_t esr;
    uint32_t icr_high;
    uint32_t lvt[EMU_APIC_LVT_COUNT];
    uint32_t timer_initial;
    uint32_t timer_current;
    uint32_t timer_divide;     /* raw DCR value */
    uint32_t timer_div_counter /* internal: cycles until next decrement */
        ;
} EmuApicLocal;

extern const EmuDevOps emu_apic_local_ops;

void emu_apic_local_init(EmuApicLocal *apic, uint8_t id);
void emu_apic_local_reset(EmuApicLocal *apic);
bool emu_apic_local_register(EmuApicLocal *apic, EmuBus *bus, uint64_t base);

/* Raise/lower an interrupt request vector (IRR bit semantics). */
void emu_apic_local_raise(EmuApicLocal *apic, int vector);
void emu_apic_local_lower(EmuApicLocal *apic, int vector);

/* True when a vector passes the TPR/PPR priority filter. */
bool emu_apic_local_has_pending(const EmuApicLocal *apic);

/* Move the highest-priority deliverable vector from IRR to ISR and return it;
 * -1 when nothing is deliverable (disabled, none pending, or priority-masked). */
int emu_apic_local_ack(EmuApicLocal *apic);

#endif /* TATUM_EMU_APIC_LOCAL_H */
