/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_pit8254.h"

#include <string.h>

static void pit_set_irq0(EmuPit8254 *pit, bool asserted) {
    if (pit->irq_fn != NULL) {
        pit->irq_fn(pit->irq_user, 0, asserted);
    }
}

static uint32_t pit_read(void *user, uint64_t offset, int width) {
    EmuPit8254 *pit = (EmuPit8254 *)user;
    EmuPitChannel *ch;
    uint16_t val;

    (void)width;
    if (offset >= 3) {
        return 0xFFu;
    }
    ch = &pit->ch[offset];
    val = ch->latched ? ch->latch_val : ch->counter;

    if (ch->access == 1u) {
        ch->latched = false;
        return (uint32_t)(val & 0xFFu);
    }
    if (ch->access == 2u) {
        ch->latched = false;
        return (uint32_t)((val >> 8) & 0xFFu);
    }
    /* access == 3: lo then hi */
    if (!ch->rw_hi_read) {
        ch->rw_hi_read = true;
        return (uint32_t)(val & 0xFFu);
    }
    ch->rw_hi_read = false;
    ch->latched = false;
    return (uint32_t)((val >> 8) & 0xFFu);
}

static void pit_load_channel(EmuPit8254 *pit, int idx, EmuPitChannel *ch) {
    ch->counter = ch->reload;
    ch->active = true;
    ch->output = (ch->mode == 2u || ch->mode == 3u);
    if (idx == 0 && ch->mode == 0u) {
        pit_set_irq0(pit, false);
    }
}

static void pit_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPit8254 *pit = (EmuPit8254 *)user;
    uint8_t b = (uint8_t)(value & 0xFFu);

    (void)width;
    if (offset == 3) {
        int idx = (int)((b >> 6) & 0x03u);
        uint8_t access = (uint8_t)((b >> 4) & 0x03u);
        uint8_t mode = (uint8_t)((b >> 1) & 0x07u);
        EmuPitChannel *ch;

        if (idx == 3) {
            /* Read-back command (minimal latch support) */
            int i;
            if ((b & 0x20u) == 0) {
                for (i = 0; i < 3; i++) {
                    if ((b & (uint8_t)(1u << (i + 1))) != 0) {
                        pit->ch[i].latch_val = pit->ch[i].counter;
                        pit->ch[i].latched = true;
                        pit->ch[i].rw_hi_read = false;
                    }
                }
            }
            return;
        }
        ch = &pit->ch[idx];
        if (access == 0) {
            /* Counter latch command */
            ch->latch_val = ch->counter;
            ch->latched = true;
            ch->rw_hi_read = false;
            return;
        }
        if (mode > 5u) {
            mode = (uint8_t)(mode & 0x03u);
        }
        ch->access = access;
        ch->mode = mode;
        ch->rw_hi_write = false;
        ch->rw_hi_read = false;
        ch->latched = false;
        ch->active = false;
        ch->output = (mode != 0u);
        if (idx == 0 && mode == 0u) {
            pit_set_irq0(pit, false);
        }
        return;
    }

    {
        EmuPitChannel *ch = &pit->ch[offset];
        if (ch->access == 1u) {
            ch->reload = (uint16_t)((ch->reload & 0xFF00u) | b);
            pit_load_channel(pit, (int)offset, ch);
        } else if (ch->access == 2u) {
            ch->reload = (uint16_t)((ch->reload & 0x00FFu) | ((uint16_t)b << 8));
            pit_load_channel(pit, (int)offset, ch);
        } else {
            if (!ch->rw_hi_write) {
                ch->reload = (uint16_t)((ch->reload & 0xFF00u) | b);
                ch->rw_hi_write = true;
            } else {
                ch->reload = (uint16_t)((ch->reload & 0x00FFu) | ((uint16_t)b << 8));
                ch->rw_hi_write = false;
                pit_load_channel(pit, (int)offset, ch);
            }
        }
    }
}

static void pit_step_channel(EmuPit8254 *pit, int idx) {
    EmuPitChannel *ch = &pit->ch[idx];

    if (!ch->active || !ch->gate) {
        return;
    }
    if (ch->mode == 0u) {
        if (ch->counter > 0) {
            ch->counter--;
            if (ch->counter == 0 && !ch->output) {
                ch->output = true;
                if (idx == 0) {
                    pit_set_irq0(pit, true);
                }
            }
        }
    } else if (ch->mode == 2u) {
        if (ch->counter > 1u) {
            ch->counter--;
        } else {
            ch->counter = ch->reload;
            ch->output = false;
            if (idx == 0) {
                pit_set_irq0(pit, true);
                pit_set_irq0(pit, false);
            }
            ch->output = true;
        }
    } else if (ch->mode == 3u) {
        if (ch->counter > 2u) {
            ch->counter = (uint16_t)(ch->counter - 2u);
        } else {
            bool prev = ch->output;
            ch->counter = ch->reload;
            ch->output = !prev;
            if (idx == 0 && !prev && ch->output) {
                pit_set_irq0(pit, true);
                pit_set_irq0(pit, false);
            }
        }
    }
}

static void pit_tick_op(void *user, uint64_t cycles) {
    emu_pit8254_tick((EmuPit8254 *)user, cycles);
}

static void pit_reset_op(void *user) { emu_pit8254_reset((EmuPit8254 *)user); }

const EmuDevOps emu_pit8254_ops = {
    pit_read,
    pit_write,
    pit_tick_op,
    pit_reset_op,
};

void emu_pit8254_init(EmuPit8254 *pit, uint64_t ticks_per_count, EmuIrqLineFn irq_fn,
                      void *irq_user) {
    if (pit == NULL) {
        return;
    }
    memset(pit, 0, sizeof(*pit));
    pit->ticks_per_count = ticks_per_count > 0 ? ticks_per_count : 1u;
    pit->irq_fn = irq_fn;
    pit->irq_user = irq_user;
    emu_pit8254_reset(pit);
}

void emu_pit8254_reset(EmuPit8254 *pit) {
    int i;

    if (pit == NULL) {
        return;
    }
    pit->cycle_rem = 0;
    for (i = 0; i < 3; i++) {
        memset(&pit->ch[i], 0, sizeof(pit->ch[i]));
        pit->ch[i].gate = true;
        pit->ch[i].access = 3u;
    }
}

bool emu_pit8254_register(EmuPit8254 *pit, EmuBus *bus) {
    if (pit == NULL || bus == NULL) {
        return false;
    }
    if (!emu_bus_register_device(bus, &emu_pit8254_ops, pit)) {
        return false;
    }
    return emu_bus_register_port(bus, 0x40u, 4u, &emu_pit8254_ops, pit);
}

void emu_pit8254_tick(EmuPit8254 *pit, uint64_t cycles) {
    uint64_t total;
    uint64_t steps;
    uint64_t s;

    if (pit == NULL || cycles == 0) {
        return;
    }
    total = pit->cycle_rem + cycles;
    steps = total / pit->ticks_per_count;
    pit->cycle_rem = total % pit->ticks_per_count;

    for (s = 0; s < steps; s++) {
        pit_step_channel(pit, 0);
        pit_step_channel(pit, 1);
        pit_step_channel(pit, 2);
    }
}
