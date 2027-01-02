/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_rtc146818.h"

#include <string.h>

#define RTC_REG_SEC 0x00u
#define RTC_REG_MIN 0x02u
#define RTC_REG_HOUR 0x04u
#define RTC_REG_DAY 0x07u
#define RTC_REG_MONTH 0x08u
#define RTC_REG_YEAR 0x09u
#define RTC_REG_A 0x0Au
#define RTC_REG_B 0x0Bu
#define RTC_REG_C 0x0Cu
#define RTC_REG_D 0x0Du
#define RTC_REG_CENTURY 0x32u

#define RTC_B_DM 0x04u /* 1 = binary, 0 = BCD */
#define RTC_B_24H 0x02u
#define RTC_B_UIE 0x10u
#define RTC_B_SET 0x80u

static uint8_t to_bcd(uint8_t v) { return (uint8_t)(((v / 10u) << 4) | (v % 10u)); }

static uint8_t from_bcd(uint8_t v) { return (uint8_t)(((v >> 4) & 0x0Fu) * 10u + (v & 0x0Fu)); }

static uint8_t rtc_decode(const EmuRtc146818 *rtc, uint8_t reg) {
    uint8_t v = rtc->regs[reg];
    return ((rtc->regs[RTC_REG_B] & RTC_B_DM) != 0) ? v : from_bcd(v);
}

static void rtc_encode(EmuRtc146818 *rtc, uint8_t reg, uint8_t val) {
    rtc->regs[reg] = ((rtc->regs[RTC_REG_B] & RTC_B_DM) != 0) ? val : to_bcd(val);
}

static uint8_t days_in_month(uint8_t month, uint8_t year, uint8_t century) {
    static const uint8_t mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    uint32_t full_year = (uint32_t)century * 100u + year;
    bool leap = (full_year % 4u == 0u) && ((full_year % 100u != 0u) || (full_year % 400u == 0u));

    if (month < 1u || month > 12u) {
        return 30u;
    }
    if (month == 2u && leap) {
        return 29u;
    }
    return mdays[month - 1u];
}

static void rtc_advance_one_sec(EmuRtc146818 *rtc) {
    uint8_t sec, min, hour, day, month, year, century;

    if ((rtc->regs[RTC_REG_B] & RTC_B_SET) != 0) {
        return;
    }
    sec = rtc_decode(rtc, RTC_REG_SEC);
    min = rtc_decode(rtc, RTC_REG_MIN);
    hour = rtc_decode(rtc, RTC_REG_HOUR);
    day = rtc_decode(rtc, RTC_REG_DAY);
    month = rtc_decode(rtc, RTC_REG_MONTH);
    year = rtc_decode(rtc, RTC_REG_YEAR);
    century = rtc_decode(rtc, RTC_REG_CENTURY);

    sec++;
    if (sec >= 60u) {
        sec = 0;
        min++;
        if (min >= 60u) {
            min = 0;
            hour++;
            if (hour >= 24u) {
                hour = 0;
                day++;
                if (day > days_in_month(month, year, century)) {
                    day = 1u;
                    month++;
                    if (month > 12u) {
                        month = 1u;
                        year++;
                        if (year >= 100u) {
                            year = 0;
                            century++;
                        }
                    }
                }
            }
        }
    }

    rtc_encode(rtc, RTC_REG_SEC, sec);
    rtc_encode(rtc, RTC_REG_MIN, min);
    rtc_encode(rtc, RTC_REG_HOUR, hour);
    rtc_encode(rtc, RTC_REG_DAY, day);
    rtc_encode(rtc, RTC_REG_MONTH, month);
    rtc_encode(rtc, RTC_REG_YEAR, year);
    rtc_encode(rtc, RTC_REG_CENTURY, century);

    rtc->regs[RTC_REG_C] |= 0x10u; /* UF: update-ended flag */
    if ((rtc->regs[RTC_REG_B] & RTC_B_UIE) != 0) {
        rtc->regs[RTC_REG_C] |= 0x80u; /* IRQF */
        if (rtc->irq_fn != NULL) {
            rtc->irq_fn(rtc->irq_user, 8, true);
        }
    }
}

static uint32_t rtc_read(void *user, uint64_t offset, int width) {
    EmuRtc146818 *rtc = (EmuRtc146818 *)user;
    uint8_t val;

    (void)width;
    if (offset == 0) {
        return rtc->index;
    }
    val = rtc->regs[rtc->index & 0x7Fu];
    if ((rtc->index & 0x7Fu) == RTC_REG_C) {
        rtc->regs[RTC_REG_C] = 0;
        if (rtc->irq_fn != NULL) {
            rtc->irq_fn(rtc->irq_user, 8, false);
        }
    }
    return val;
}

static void rtc_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuRtc146818 *rtc = (EmuRtc146818 *)user;
    uint8_t b = (uint8_t)(value & 0xFFu);

    (void)width;
    if (offset == 0) {
        rtc->index = (uint8_t)(b & 0x7Fu);
        rtc->nmi_disabled = ((b & 0x80u) != 0);
        return;
    }
    if ((rtc->index & 0x7Fu) == RTC_REG_C || (rtc->index & 0x7Fu) == RTC_REG_D) {
        return; /* Read-only status registers */
    }
    rtc->regs[rtc->index & 0x7Fu] = b;
}

static void rtc_tick_op(void *user, uint64_t cycles) {
    emu_rtc146818_tick((EmuRtc146818 *)user, cycles);
}

static void rtc_reset_op(void *user) { emu_rtc146818_reset((EmuRtc146818 *)user); }

const EmuDevOps emu_rtc146818_ops = {
    rtc_read,
    rtc_write,
    rtc_tick_op,
    rtc_reset_op,
};

void emu_rtc146818_init(EmuRtc146818 *rtc, uint64_t ticks_per_sec, EmuIrqLineFn irq_fn,
                        void *irq_user) {
    if (rtc == NULL) {
        return;
    }
    memset(rtc, 0, sizeof(*rtc));
    rtc->ticks_per_sec = ticks_per_sec > 0 ? ticks_per_sec : 1u;
    rtc->irq_fn = irq_fn;
    rtc->irq_user = irq_user;
    emu_rtc146818_reset(rtc);
}

void emu_rtc146818_reset(EmuRtc146818 *rtc) {
    if (rtc == NULL) {
        return;
    }
    memset(rtc->regs, 0, sizeof(rtc->regs));
    rtc->index = 0;
    rtc->nmi_disabled = false;
    rtc->cycle_rem = 0;
    rtc->regs[RTC_REG_A] = 0x26u; /* 32.768 kHz divider, 1024 Hz periodic */
    rtc->regs[RTC_REG_B] = RTC_B_24H;
    rtc->regs[RTC_REG_D] = 0x80u; /* VRT: valid RAM and time */
}

bool emu_rtc146818_register(EmuRtc146818 *rtc, EmuBus *bus) {
    if (rtc == NULL || bus == NULL) {
        return false;
    }
    if (!emu_bus_register_device(bus, &emu_rtc146818_ops, rtc)) {
        return false;
    }
    return emu_bus_register_port(bus, 0x70u, 2u, &emu_rtc146818_ops, rtc);
}

void emu_rtc146818_set_time(EmuRtc146818 *rtc, uint8_t sec, uint8_t min, uint8_t hour, uint8_t day,
                            uint8_t month, uint8_t year, uint8_t century, bool bcd) {
    if (rtc == NULL) {
        return;
    }
    if (bcd) {
        rtc->regs[RTC_REG_B] &= (uint8_t)(~RTC_B_DM & 0xFFu);
    } else {
        rtc->regs[RTC_REG_B] |= RTC_B_DM;
    }
    rtc_encode(rtc, RTC_REG_SEC, sec);
    rtc_encode(rtc, RTC_REG_MIN, min);
    rtc_encode(rtc, RTC_REG_HOUR, hour);
    rtc_encode(rtc, RTC_REG_DAY, day);
    rtc_encode(rtc, RTC_REG_MONTH, month);
    rtc_encode(rtc, RTC_REG_YEAR, year);
    rtc_encode(rtc, RTC_REG_CENTURY, century);
}

void emu_rtc146818_tick(EmuRtc146818 *rtc, uint64_t cycles) {
    uint64_t total;
    uint64_t secs;
    uint64_t s;

    if (rtc == NULL || cycles == 0) {
        return;
    }
    total = rtc->cycle_rem + cycles;
    secs = total / rtc->ticks_per_sec;
    rtc->cycle_rem = total % rtc->ticks_per_sec;
    for (s = 0; s < secs; s++) {
        rtc_advance_one_sec(rtc);
    }
}
