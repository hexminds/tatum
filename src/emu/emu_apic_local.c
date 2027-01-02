/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room xAPIC-mode Local APIC (ADR-0324 M5 optional / TC-562).
 * Semantics hand-derived from Intel SDM Vol. 3 Ch. 12; no code copied.
 * Single-core model: self/all-including-self ICR shorthands raise against the
 * local IRR; all-excluding-self and mismatched destination fields are ignored.
 * Only fixed (000) and lowest-priority (001) delivery modes are accepted in
 * this card; SMI/NMI/INIT/StartUp are rejected silently (documented gap).
 * The spurious vector never enters IRR. */
#include "emu/emu_apic_local.h"

#include <stddef.h>
#include <string.h>

#define APIC_SVR_ENABLE 0x100u
#define APIC_LVT_MASK 0x10000u
#define APIC_LVT_PERIODIC 0x20000u
#define APIC_ICR_LEVEL_ASSERT (1u << 14)
#define APIC_ICR_TRIGGER_LEVEL (1u << 15)

static int highest_set_vector(const uint32_t regs[8]) {
    for (int i = 7; i >= 0; i--) {
        uint32_t m = regs[i];
        if (m != 0) {
            for (int bit = 31; bit >= 0; bit--) {
                if (m & (1u << bit)) {
                    return i * 32 + bit;
                }
            }
        }
    }
    return -1;
}

static void set_reg_bit(uint32_t regs[8], int vector, bool on) {
    if (vector < 0 || vector > 255) {
        return;
    }
    const uint32_t bit = 1u << (vector & 31);
    if (on) {
        regs[vector >> 5] |= bit;
    } else {
        regs[vector >> 5] &= ~bit;
    }
}

static bool apic_enabled(const EmuApicLocal *a) { return (a->svr & APIC_SVR_ENABLE) != 0; }

/* SDM Vol.3 §12.4.8? PPR = ISRV[7:4]:0 if ISRV class > TPR class, else TPR. */
static void apic_update_ppr(EmuApicLocal *a) {
    uint32_t ppr = a->tpr & 0xF0u;
    const uint32_t tpr_class = (a->tpr >> 4) & 7u;
    const int isrv = highest_set_vector(a->isr);
    if (isrv >= 0) {
        const uint32_t isr_class = ((uint32_t)isrv >> 4) & 7u;
        if (isr_class > tpr_class) {
            ppr = ((uint32_t)isrv) & 0xF0u;
        }
    }
    a->ppr = ppr;
}

static void apic_raise(EmuApicLocal *a, int vector) {
    if (!apic_enabled(a) || vector < 0 || vector > 254 || vector == (int)(a->svr & 0xFFu)) {
        return; /* spurious vector and disabled APIC never enter IRR */
    }
    set_reg_bit(a->irr, vector, true);
}

void emu_apic_local_init(EmuApicLocal *apic, uint8_t id) {
    if (apic == NULL) {
        return;
    }
    memset(apic, 0, sizeof(*apic));
    apic->id = (uint32_t)id;
    apic->dfr = 0xF0000000u; /* flat model default */
    apic->svr = 0xFFu;       /* spurious 0xFF, disabled */
    for (uint32_t i = 0; i < EMU_APIC_LVT_COUNT; i++) {
        apic->lvt[i] = APIC_LVT_MASK;
    }
}

void emu_apic_local_reset(EmuApicLocal *apic) {
    if (apic == NULL) {
        return;
    }
    /* APIC ID survives reset; all other state returns to init defaults. */
    emu_apic_local_init(apic, (uint8_t)apic->id);
}

bool emu_apic_local_register(EmuApicLocal *apic, EmuBus *bus, uint64_t base) {
    if (apic == NULL || bus == NULL) {
        return false;
    }
    if (!emu_bus_register_device(bus, &emu_apic_local_ops, apic)) {
        return false;
    }
    return emu_bus_register_mmio(bus, base, EMU_APIC_PAGE_SIZE, &emu_apic_local_ops, apic);
}

void emu_apic_local_raise(EmuApicLocal *apic, int vector) {
    if (apic == NULL) {
        return;
    }
    apic_raise(apic, vector);
}

void emu_apic_local_lower(EmuApicLocal *apic, int vector) {
    if (apic == NULL) {
        return;
    }
    set_reg_bit(apic->irr, vector, false);
}

bool emu_apic_local_has_pending(const EmuApicLocal *apic) {
    if (apic == NULL) {
        return false;
    }
    const int v = highest_set_vector(apic->irr);
    return v >= 0 && (((uint32_t)v >> 4) > ((apic->ppr >> 4) & 7u));
}

int emu_apic_local_ack(EmuApicLocal *apic) {
    if (apic == NULL || !apic_enabled(apic)) {
        return -1;
    }
    const int v = highest_set_vector(apic->irr);
    if (v < 0) {
        return -1;
    }
    if (((uint32_t)v >> 4) <= ((apic->ppr >> 4) & 7u)) {
        return -1; /* priority-masked */
    }
    set_reg_bit(apic->irr, v, false);
    set_reg_bit(apic->isr, v, true);
    apic_update_ppr(apic);
    return v;
}

/* ---- register file (MMIO, 16-byte stride, dword access) ---- */

static uint32_t apic_reg_read(EmuApicLocal *a, uint32_t off) {
    if (off >= EMU_APIC_OFF_ISR_BASE && off < EMU_APIC_OFF_TMR_BASE) {
        const uint32_t idx = (off - EMU_APIC_OFF_ISR_BASE) / 0x10u;
        if ((off - EMU_APIC_OFF_ISR_BASE) % 0x10u == 0 && idx < 8) {
            return a->isr[idx];
        }
        return 0xFFFFFFFFu;
    }
    if (off >= EMU_APIC_OFF_TMR_BASE && off < EMU_APIC_OFF_IRR_BASE) {
        const uint32_t idx = (off - EMU_APIC_OFF_TMR_BASE) / 0x10u;
        if ((off - EMU_APIC_OFF_TMR_BASE) % 0x10u == 0 && idx < 8) {
            return a->tmr[idx];
        }
        return 0xFFFFFFFFu;
    }
    if (off >= EMU_APIC_OFF_IRR_BASE && off < EMU_APIC_OFF_ESR) {
        const uint32_t idx = (off - EMU_APIC_OFF_IRR_BASE) / 0x10u;
        if ((off - EMU_APIC_OFF_IRR_BASE) % 0x10u == 0 && idx < 8) {
            return a->irr[idx];
        }
        return 0xFFFFFFFFu;
    }
    if (off >= 0x320u && off < 0x380u) {
        const uint32_t idx = (off - 0x320u) / 0x10u;
        if ((off - 0x320u) % 0x10u == 0 && idx < EMU_APIC_LVT_COUNT) {
            return a->lvt[idx];
        }
        return 0xFFFFFFFFu;
    }
    switch (off) {
    case EMU_APIC_OFF_ID:
        return a->id << 24;
    case EMU_APIC_OFF_VERSION:
        return EMU_APIC_VERSION_REG;
    case EMU_APIC_OFF_TPR:
        return a->tpr;
    case EMU_APIC_OFF_PPR:
        return a->ppr;
    case EMU_APIC_OFF_LDR:
        return a->ldr;
    case EMU_APIC_OFF_DFR:
        return a->dfr;
    case EMU_APIC_OFF_SVR:
        return a->svr;
    case EMU_APIC_OFF_ESR:
        return a->esr;
    case EMU_APIC_OFF_ICR_LOW:
        return 0u; /* ICR low is write-only in this model; ESI/ICR read is not required */
    case EMU_APIC_OFF_ICR_HIGH:
        return a->icr_high << 24;
    case EMU_APIC_OFF_TIMER_ICR:
        return a->timer_initial;
    case EMU_APIC_OFF_TIMER_CCR:
        return a->timer_current;
    case EMU_APIC_OFF_TIMER_DCR:
        return a->timer_divide;
    default:
        return 0xFFFFFFFFu;
    }
}

static void apic_icr_write(EmuApicLocal *a, uint32_t low) {
    const uint32_t mode = (low >> 8) & 7u;
    const uint32_t shorthand = (low >> 18) & 3u;
    int vector = (int)(low & 0xFFu);

    if (!apic_enabled(a) || (low & APIC_ICR_LEVEL_ASSERT) == 0) {
        return;
    }
    if (mode > 1u) {
        return; /* fixed / lowest only (documented gap) */
    }
    if (shorthand == 0u) {
        const uint32_t dest = a->icr_high & 0xFFu; /* stored pre-shifted: bits 31..24 */
        if (dest != a->id) {
            return;
        }
    } else if (shorthand == 3u) {
        return; /* all-excluding-self: no other core exists */
    }
    if ((low & APIC_ICR_TRIGGER_LEVEL) != 0) {
        set_reg_bit(a->tmr, vector, true);
    }
    apic_raise(a, vector);
}

static void apic_reg_write(EmuApicLocal *a, uint32_t off, uint32_t v) {
    if (off >= 0x320u && off < 0x380u) {
        const uint32_t idx = (off - 0x320u) / 0x10u;
        if ((off - 0x320u) % 0x10u == 0 && idx < EMU_APIC_LVT_COUNT) {
            a->lvt[idx] = v & 0x3FFFFu; /* vector, mode, polarity/trigger, mask, periodic */
        }
        return;
    }
    switch (off) {
    case EMU_APIC_OFF_ID:
        a->id = v >> 24;
        return;
    case EMU_APIC_OFF_TPR:
        a->tpr = v & 0xFFu;
        apic_update_ppr(a);
        return;
    case EMU_APIC_OFF_EOI: {
        if (!apic_enabled(a)) {
            return;
        }
        const int v_isr = highest_set_vector(a->isr);
        if (v_isr >= 0) {
            set_reg_bit(a->isr, v_isr, false);
            apic_update_ppr(a);
        }
        return;
    }
    case EMU_APIC_OFF_LDR:
        a->ldr = v & 0xFF000000u;
        return;
    case EMU_APIC_OFF_DFR:
        a->dfr = v & 0xF0000000u;
        return;
    case EMU_APIC_OFF_SVR:
        a->svr = v & 0x1FFu;
        apic_update_ppr(a);
        return;
    case EMU_APIC_OFF_ESR:
        a->esr = 0; /* any write clears the accumulated error bits */
        return;
    case EMU_APIC_OFF_ICR_LOW:
        apic_icr_write(a, v);
        return;
    case EMU_APIC_OFF_ICR_HIGH:
        a->icr_high = v >> 24;
        return;
    case EMU_APIC_OFF_TIMER_ICR:
        a->timer_initial = v;
        a->timer_current = v;
        a->timer_div_counter = 0;
        return;
    case EMU_APIC_OFF_TIMER_DCR:
        a->timer_divide = v & 0xBu;
        return;
    default:
        return; /* ISR/TMR/IRR/CCR and unmapped offsets are read-only */
    }
}

/* ---- EmuDevOps surface ---- */

static uint32_t apic_ops_read(void *user, uint64_t offset, int width) {
    EmuApicLocal *a = (EmuApicLocal *)user;
    if (a == NULL || width < 4) {
        return 0xFFFFFFFFu;
    }
    return apic_reg_read(a, (uint32_t)offset);
}

static void apic_ops_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuApicLocal *a = (EmuApicLocal *)user;
    if (a == NULL || width < 4) {
        return;
    }
    apic_reg_write(a, (uint32_t)offset, value);
}

static uint32_t divide_value(uint32_t dcr) {
    switch (dcr & 0xBu) {
    case 0u:
        return 2;
    case 1u:
        return 4;
    case 2u:
        return 8;
    case 3u:
        return 16;
    case 8u:
        return 32;
    case 9u:
        return 64;
    case 10u:
        return 128;
    case 11u:
        return 1;
    default:
        return 2; /* 4..7 reserved: clean-room choice, divide by 2 */
    }
}

static void apic_timer_tick(EmuApicLocal *a, uint64_t cycles) {
    const uint32_t div = divide_value(a->timer_divide);
    const bool periodic = (a->lvt[0] & APIC_LVT_PERIODIC) != 0 && a->timer_initial > 0;

    if (div == 0u || (a->timer_initial == 0u && a->timer_current == 0u)) {
        a->timer_div_counter = 0;
        return;
    }
    while (cycles > 0) {
        const uint64_t step = (uint64_t)div - a->timer_div_counter;
        if (cycles < step) {
            a->timer_div_counter += (uint32_t)cycles;
            return;
        }
        cycles -= step;
        a->timer_div_counter = 0;
        if (a->timer_current > 0u) {
            a->timer_current--;
            if (a->timer_current == 0u) {
                if (!(a->lvt[0] & APIC_LVT_MASK)) {
                    apic_raise(a, (int)(a->lvt[0] & 0xFFu));
                }
                if (periodic) {
                    a->timer_current = a->timer_initial;
                }
            }
        } else if (!periodic) {
            a->timer_div_counter = 0;
            return; /* one-shot expired: idle */
        }
    }
}

static void apic_ops_tick(void *user, uint64_t cycles) {
    if (user != NULL) {
        apic_timer_tick((EmuApicLocal *)user, cycles);
    }
}

static void apic_ops_reset(void *user) { emu_apic_local_reset((EmuApicLocal *)user); }

const EmuDevOps emu_apic_local_ops = {apic_ops_read, apic_ops_write, apic_ops_tick, apic_ops_reset};
