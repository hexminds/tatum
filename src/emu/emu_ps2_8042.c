/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_ps2_8042.h"

#include <string.h>

#define PS2_STS_OBF 0x01u  /* Output buffer full */
#define PS2_STS_SYSF 0x04u /* System flag */

static void ps2_set_irq1(EmuPs28042 *ps2, bool asserted) {
    if (asserted != ps2->irq1_asserted) {
        ps2->irq1_asserted = asserted;
        if (ps2->irq_fn != NULL) {
            ps2->irq_fn(ps2->irq_user, 1, asserted);
        }
    }
}

static void ps2_set_a20(EmuPs28042 *ps2, bool enabled) {
    if (enabled != ps2->a20_enabled) {
        ps2->a20_enabled = enabled;
        if (enabled) {
            ps2->out_port |= 0x02u;
        } else {
            ps2->out_port &= (uint8_t)0xFDu;
        }
        if (ps2->a20_fn != NULL) {
            ps2->a20_fn(ps2->a20_user, enabled);
        }
    }
}

static void ps2_push_ctrl(EmuPs28042 *ps2, uint8_t b) {
    ps2->ctrl_byte = b;
    ps2->has_ctrl_byte = true;
}

static uint32_t ps2_read(void *user, uint64_t offset, int width) {
    EmuPs28042 *ps2 = (EmuPs28042 *)user;
    uint8_t b = 0;

    (void)width;
    if (offset == 4u) {
        uint8_t status = PS2_STS_SYSF;
        if (ps2->has_ctrl_byte || ps2->kbd_count > 0) {
            status |= PS2_STS_OBF;
        }
        return status;
    }
    if (offset == 0u) {
        if (ps2->has_ctrl_byte) {
            ps2->has_ctrl_byte = false;
            return ps2->ctrl_byte;
        }
        if (ps2->kbd_count > 0) {
            b = ps2->kbd_q[ps2->kbd_head];
            ps2->kbd_head = (uint16_t)((ps2->kbd_head + 1u) % EMU_PS2_QUEUE_CAP);
            ps2->kbd_count--;
            if (ps2->kbd_count == 0) {
                ps2_set_irq1(ps2, false);
            }
            return b;
        }
    }
    return 0;
}

static void ps2_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPs28042 *ps2 = (EmuPs28042 *)user;
    uint8_t b = (uint8_t)(value & 0xFFu);

    (void)width;
    if (offset == 4u) {
        ps2->pending_cmd = 0;
        switch (b) {
        case 0x20u:
            ps2_push_ctrl(ps2, ps2->config);
            break;
        case 0x60u:
            ps2->pending_cmd = b;
            break;
        case 0xAAu:
            ps2_push_ctrl(ps2, 0x55u);
            break;
        case 0xABu:
            ps2_push_ctrl(ps2, 0x00u);
            break;
        case 0xADu:
            ps2->kbd_disabled = true;
            break;
        case 0xAEu:
            ps2->kbd_disabled = false;
            break;
        case 0xD0u:
            ps2_push_ctrl(ps2, ps2->out_port);
            break;
        case 0xD1u:
            ps2->pending_cmd = b;
            break;
        case 0xFEu:
            ps2->reset_requested = true;
            break;
        default:
            break;
        }
        return;
    }

    if (offset == 0u) {
        if (ps2->pending_cmd == 0x60u) {
            ps2->config = b;
            ps2->pending_cmd = 0;
        } else if (ps2->pending_cmd == 0xD1u) {
            ps2->out_port = b;
            ps2_set_a20(ps2, (b & 0x02u) != 0);
            ps2->pending_cmd = 0;
        }
    }
}

static uint32_t fast_a20_read(void *user, uint64_t offset, int width) {
    EmuPs28042 *ps2 = (EmuPs28042 *)user;
    (void)offset;
    (void)width;
    return ps2->a20_enabled ? 0x02u : 0x00u;
}

static void fast_a20_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPs28042 *ps2 = (EmuPs28042 *)user;
    (void)offset;
    (void)width;
    if ((value & 0x01u) != 0) {
        ps2->reset_requested = true;
    }
    ps2_set_a20(ps2, (value & 0x02u) != 0);
}

static uint32_t ps2_cmd_read(void *user, uint64_t offset, int width) {
    (void)offset;
    return ps2_read(user, 4u, width);
}

static void ps2_cmd_write(void *user, uint64_t offset, int width, uint32_t value) {
    (void)offset;
    ps2_write(user, 4u, width, value);
}

static void ps2_reset_op(void *user) { emu_ps2_8042_reset((EmuPs28042 *)user); }

const EmuDevOps emu_ps2_8042_ops = {
    ps2_read,
    ps2_write,
    NULL,
    ps2_reset_op,
};

static const EmuDevOps k_ps2_cmd_ops = {
    ps2_cmd_read,
    ps2_cmd_write,
    NULL,
    NULL,
};

const EmuDevOps emu_fast_a20_ops = {
    fast_a20_read,
    fast_a20_write,
    NULL,
    NULL,
};

void emu_ps2_8042_init(EmuPs28042 *ps2, EmuA20Fn a20_fn, void *a20_user, EmuIrqLineFn irq_fn,
                       void *irq_user) {
    if (ps2 == NULL) {
        return;
    }
    memset(ps2, 0, sizeof(*ps2));
    ps2->a20_fn = a20_fn;
    ps2->a20_user = a20_user;
    ps2->irq_fn = irq_fn;
    ps2->irq_user = irq_user;
    emu_ps2_8042_reset(ps2);
}

void emu_ps2_8042_reset(EmuPs28042 *ps2) {
    if (ps2 == NULL) {
        return;
    }
    ps2->config = 0x01u; /* IRQ1 enabled by default */
    ps2->out_port = 0x01u;
    ps2->pending_cmd = 0;
    ps2->kbd_head = ps2->kbd_tail = ps2->kbd_count = 0;
    ps2->ctrl_byte = 0;
    ps2->has_ctrl_byte = false;
    ps2->kbd_disabled = false;
    ps2->reset_requested = false;
    ps2->a20_enabled = false;
    ps2->irq1_asserted = false;
}

bool emu_ps2_8042_register(EmuPs28042 *ps2, EmuBus *bus, bool register_fast_a20) {
    if (ps2 == NULL || bus == NULL) {
        return false;
    }
    if (!emu_bus_register_device(bus, &emu_ps2_8042_ops, ps2)) {
        return false;
    }
    if (!emu_bus_register_port(bus, 0x60u, 1u, &emu_ps2_8042_ops, ps2)) {
        return false;
    }
    if (!emu_bus_register_port(bus, 0x64u, 1u, &k_ps2_cmd_ops, ps2)) {
        return false;
    }
    if (register_fast_a20) {
        return emu_bus_register_port(bus, 0x92u, 1u, &emu_fast_a20_ops, ps2);
    }
    return true;
}

bool emu_ps2_8042_push_key(EmuPs28042 *ps2, uint8_t scancode) {
    if (ps2 == NULL || ps2->kbd_disabled || ps2->kbd_count >= EMU_PS2_QUEUE_CAP) {
        return false;
    }
    ps2->kbd_q[ps2->kbd_tail] = scancode;
    ps2->kbd_tail = (uint16_t)((ps2->kbd_tail + 1u) % EMU_PS2_QUEUE_CAP);
    ps2->kbd_count++;
    if ((ps2->config & 0x01u) != 0) {
        ps2_set_irq1(ps2, true);
    }
    return true;
}
