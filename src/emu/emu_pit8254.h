/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room Intel 8254 Programmable Interval Timer (ADR-0324 M5a).
 * Deterministic tick countdown only; never reads host wall clock. */
#ifndef TATUM_EMU_PIT8254_H
#define TATUM_EMU_PIT8254_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_bus.h"

typedef struct EmuPitChannel {
    uint16_t reload;
    uint16_t counter;
    uint16_t latch_val;
    uint8_t mode;   /* 0..5 (0, 2, 3 modeled) */
    uint8_t access; /* 1=lo, 2=hi, 3=lo/hi */
    bool rw_hi_write;
    bool rw_hi_read;
    bool latched;
    bool active;
    bool output;
    bool gate;
} EmuPitChannel;

typedef struct EmuPit8254 {
    EmuPitChannel ch[3];
    uint64_t ticks_per_count;
    uint64_t cycle_rem;
    EmuIrqLineFn irq_fn;
    void *irq_user;
} EmuPit8254;

extern const EmuDevOps emu_pit8254_ops;

void emu_pit8254_init(EmuPit8254 *pit, uint64_t ticks_per_count, EmuIrqLineFn irq_fn,
                      void *irq_user);
void emu_pit8254_reset(EmuPit8254 *pit);
bool emu_pit8254_register(EmuPit8254 *pit, EmuBus *bus);
void emu_pit8254_tick(EmuPit8254 *pit, uint64_t cycles);

#endif /* TATUM_EMU_PIT8254_H */
