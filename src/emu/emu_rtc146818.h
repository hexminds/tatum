/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room MC146818 CMOS/RTC (ADR-0324 M5a).
 * Deterministic tick-driven timekeeping; never reads host wall clock. */
#ifndef TATUM_EMU_RTC146818_H
#define TATUM_EMU_RTC146818_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_bus.h"

typedef struct EmuRtc146818 {
    uint8_t regs[128];
    uint8_t index;
    bool nmi_disabled;
    uint64_t ticks_per_sec;
    uint64_t cycle_rem;
    EmuIrqLineFn irq_fn;
    void *irq_user;
} EmuRtc146818;

extern const EmuDevOps emu_rtc146818_ops;

void emu_rtc146818_init(EmuRtc146818 *rtc, uint64_t ticks_per_sec, EmuIrqLineFn irq_fn,
                        void *irq_user);
void emu_rtc146818_reset(EmuRtc146818 *rtc);
bool emu_rtc146818_register(EmuRtc146818 *rtc, EmuBus *bus);
void emu_rtc146818_set_time(EmuRtc146818 *rtc, uint8_t sec, uint8_t min, uint8_t hour, uint8_t day,
                            uint8_t month, uint8_t year, uint8_t century, bool bcd);
void emu_rtc146818_tick(EmuRtc146818 *rtc, uint64_t cycles);

#endif /* TATUM_EMU_RTC146818_H */
