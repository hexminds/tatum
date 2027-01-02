/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room IBM PC/AT 8042 PS/2 keyboard controller + A20 gate (ADR-0324 M5a). */
#ifndef TATUM_EMU_PS2_8042_H
#define TATUM_EMU_PS2_8042_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_bus.h"

#define EMU_PS2_QUEUE_CAP 64u

typedef void (*EmuA20Fn)(void *user, bool enabled);

typedef struct EmuPs28042 {
    uint8_t config;
    uint8_t out_port;
    uint8_t pending_cmd;
    uint8_t kbd_q[EMU_PS2_QUEUE_CAP];
    uint16_t kbd_head;
    uint16_t kbd_tail;
    uint16_t kbd_count;
    uint8_t ctrl_byte;
    bool has_ctrl_byte;
    bool kbd_disabled;
    bool reset_requested;
    bool a20_enabled;
    bool irq1_asserted;
    EmuA20Fn a20_fn;
    void *a20_user;
    EmuIrqLineFn irq_fn;
    void *irq_user;
} EmuPs28042;

extern const EmuDevOps emu_ps2_8042_ops;
extern const EmuDevOps emu_fast_a20_ops;

void emu_ps2_8042_init(EmuPs28042 *ps2, EmuA20Fn a20_fn, void *a20_user, EmuIrqLineFn irq_fn,
                       void *irq_user);
void emu_ps2_8042_reset(EmuPs28042 *ps2);
bool emu_ps2_8042_register(EmuPs28042 *ps2, EmuBus *bus, bool register_fast_a20);
bool emu_ps2_8042_push_key(EmuPs28042 *ps2, uint8_t scancode);

#endif /* TATUM_EMU_PS2_8042_H */
