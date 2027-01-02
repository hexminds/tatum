/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room dual Intel 8259A Programmable Interrupt Controller (ADR-0324 M5a). */
#ifndef TATUM_EMU_PIC8259_H
#define TATUM_EMU_PIC8259_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_bus.h"

typedef struct EmuPic8259Chip {
    uint8_t irr;        /* Interrupt Request Register */
    uint8_t isr;        /* In-Service Register */
    uint8_t imr;        /* Interrupt Mask Register */
    uint8_t icw_step;   /* 0 = ready for OCW, 1..4 = expecting ICW2..ICW4 */
    uint8_t icw_expect; /* Highest ICW step required (3 or 4) */
    uint8_t icw[4];     /* Saved ICW1..ICW4 */
    uint8_t vector_base;
    bool read_isr; /* OCW3: true reads ISR, false reads IRR */
    bool auto_eoi; /* ICW4 bit 1 */
} EmuPic8259Chip;

typedef struct EmuPic8259 {
    EmuPic8259Chip master;
    EmuPic8259Chip slave;
} EmuPic8259;

extern const EmuDevOps emu_pic8259_master_ops;
extern const EmuDevOps emu_pic8259_slave_ops;

void emu_pic8259_init(EmuPic8259 *pic);
void emu_pic8259_reset(EmuPic8259 *pic);
bool emu_pic8259_register(EmuPic8259 *pic, EmuBus *bus);

void emu_pic8259_raise_irq(EmuPic8259 *pic, int irq);
void emu_pic8259_lower_irq(EmuPic8259 *pic, int irq);
bool emu_pic8259_has_pending(const EmuPic8259 *pic);
int emu_pic8259_ack(EmuPic8259 *pic);

#endif /* TATUM_EMU_PIC8259_H */
