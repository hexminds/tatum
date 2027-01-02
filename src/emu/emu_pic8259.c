/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_pic8259.h"

#include <string.h>

static int lowest_set_bit(uint8_t v) {
    int i;
    for (i = 0; i < 8; i++) {
        if ((v & (uint8_t)(1u << i)) != 0) {
            return i;
        }
    }
    return -1;
}

static void pic_update_cascade(EmuPic8259 *pic) {
    uint8_t slave_pending = (uint8_t)(pic->slave.irr & (uint8_t)(~pic->slave.imr));
    if (slave_pending != 0) {
        pic->master.irr |= (uint8_t)(1u << 2);
    } else {
        pic->master.irr &= (uint8_t)0xFBu;
    }
}

static int chip_highest_pending(const EmuPic8259Chip *c) {
    uint8_t pending = (uint8_t)(c->irr & (uint8_t)(~c->imr));
    int p = lowest_set_bit(pending);
    int s = lowest_set_bit(c->isr);

    if (p < 0) {
        return -1;
    }
    if (s >= 0 && s <= p) {
        return -1;
    }
    return p;
}

static uint32_t chip_read(EmuPic8259Chip *c, uint64_t offset) {
    if (offset == 0) {
        return c->read_isr ? c->isr : c->irr;
    }
    return c->imr;
}

static void chip_write(EmuPic8259 *pic, EmuPic8259Chip *c, uint64_t offset, uint32_t val) {
    uint8_t b = (uint8_t)(val & 0xFFu);

    if (offset == 0) {
        if ((b & 0x10u) != 0) {
            /* ICW1 */
            c->icw[0] = b;
            c->icw_step = 1;
            c->icw_expect = ((b & 0x01u) != 0) ? 4u : 3u;
            c->irr = 0;
            c->isr = 0;
            c->imr = 0;
            c->read_isr = false;
            c->auto_eoi = false;
        } else if ((b & 0x08u) != 0) {
            /* OCW3 */
            if ((b & 0x02u) != 0) {
                c->read_isr = ((b & 0x01u) != 0);
            }
        } else {
            /* OCW2 */
            uint8_t eoi_cmd = (uint8_t)((b >> 5) & 0x07u);
            if (eoi_cmd == 1u) {
                /* Non-specific EOI: clear highest priority ISR bit */
                int s = lowest_set_bit(c->isr);
                if (s >= 0) {
                    c->isr &= (uint8_t)~(1u << s);
                }
            } else if (eoi_cmd == 3u) {
                /* Specific EOI */
                c->isr &= (uint8_t)~(1u << (b & 0x07u));
            }
        }
    } else {
        if (c->icw_step >= 1 && c->icw_step < c->icw_expect) {
            c->icw[c->icw_step] = b;
            if (c->icw_step == 1) {
                c->vector_base = (uint8_t)(b & 0xF8u);
            } else if (c->icw_step == 3) {
                c->auto_eoi = ((b & 0x02u) != 0);
            }
            c->icw_step++;
            if (c->icw_step >= c->icw_expect) {
                c->icw_step = 0;
            }
        } else {
            /* OCW1: IMR */
            c->imr = b;
        }
    }
    pic_update_cascade(pic);
}

static uint32_t master_read(void *user, uint64_t offset, int width) {
    EmuPic8259 *pic = (EmuPic8259 *)user;
    (void)width;
    return chip_read(&pic->master, offset);
}

static void master_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPic8259 *pic = (EmuPic8259 *)user;
    (void)width;
    chip_write(pic, &pic->master, offset, value);
}

static uint32_t slave_read(void *user, uint64_t offset, int width) {
    EmuPic8259 *pic = (EmuPic8259 *)user;
    (void)width;
    return chip_read(&pic->slave, offset);
}

static void slave_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPic8259 *pic = (EmuPic8259 *)user;
    (void)width;
    chip_write(pic, &pic->slave, offset, value);
}

static void pic_reset_op(void *user) { emu_pic8259_reset((EmuPic8259 *)user); }

const EmuDevOps emu_pic8259_master_ops = {
    master_read,
    master_write,
    NULL,
    pic_reset_op,
};

const EmuDevOps emu_pic8259_slave_ops = {
    slave_read,
    slave_write,
    NULL,
    NULL,
};

void emu_pic8259_init(EmuPic8259 *pic) {
    if (pic == NULL) {
        return;
    }
    emu_pic8259_reset(pic);
}

void emu_pic8259_reset(EmuPic8259 *pic) {
    if (pic == NULL) {
        return;
    }
    memset(pic, 0, sizeof(*pic));
    pic->master.vector_base = 0x08u;
    pic->slave.vector_base = 0x70u;
}

bool emu_pic8259_register(EmuPic8259 *pic, EmuBus *bus) {
    if (pic == NULL || bus == NULL) {
        return false;
    }
    if (!emu_bus_register_device(bus, &emu_pic8259_master_ops, pic)) {
        return false;
    }
    if (!emu_bus_register_port(bus, 0x20u, 2u, &emu_pic8259_master_ops, pic)) {
        return false;
    }
    return emu_bus_register_port(bus, 0xA0u, 2u, &emu_pic8259_slave_ops, pic);
}

void emu_pic8259_raise_irq(EmuPic8259 *pic, int irq) {
    if (pic == NULL || irq < 0 || irq > 15) {
        return;
    }
    if (irq < 8) {
        pic->master.irr |= (uint8_t)(1u << irq);
    } else {
        pic->slave.irr |= (uint8_t)(1u << (irq - 8));
        pic_update_cascade(pic);
    }
}

void emu_pic8259_lower_irq(EmuPic8259 *pic, int irq) {
    if (pic == NULL || irq < 0 || irq > 15) {
        return;
    }
    if (irq < 8) {
        pic->master.irr &= (uint8_t)~(1u << irq);
    } else {
        pic->slave.irr &= (uint8_t)~(1u << (irq - 8));
        pic_update_cascade(pic);
    }
}

bool emu_pic8259_has_pending(const EmuPic8259 *pic) {
    if (pic == NULL) {
        return false;
    }
    return chip_highest_pending(&pic->master) >= 0;
}

int emu_pic8259_ack(EmuPic8259 *pic) {
    int mp;

    if (pic == NULL) {
        return -1;
    }
    pic_update_cascade(pic);
    mp = chip_highest_pending(&pic->master);
    if (mp < 0) {
        return -1;
    }
    if (!pic->master.auto_eoi) {
        pic->master.isr |= (uint8_t)(1u << mp);
    }
    pic->master.irr &= (uint8_t)~(1u << mp);

    if (mp == 2) {
        int sp = chip_highest_pending(&pic->slave);
        if (sp >= 0) {
            if (!pic->slave.auto_eoi) {
                pic->slave.isr |= (uint8_t)(1u << sp);
            }
            pic->slave.irr &= (uint8_t)~(1u << sp);
            pic_update_cascade(pic);
            return (int)(pic->slave.vector_base + (uint8_t)sp);
        }
    }
    return (int)(pic->master.vector_base + (uint8_t)mp);
}
