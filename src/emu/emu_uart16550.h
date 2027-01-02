/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room NS16550A UART (ADR-0324 M5a). */
#ifndef TATUM_EMU_UART16550_H
#define TATUM_EMU_UART16550_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_bus.h"

#define EMU_UART_BUF_CAP 256u

typedef void (*EmuUartTxFn)(void *user, uint8_t byte);

typedef struct EmuUart16550 {
    uint16_t base_port;
    int irq;
    uint8_t ier;
    uint8_t iir;
    uint8_t fcr;
    uint8_t lcr;
    uint8_t mcr;
    uint8_t lsr;
    uint8_t msr;
    uint8_t scr;
    uint8_t dll;
    uint8_t dlm;
    uint8_t rx_buf[EMU_UART_BUF_CAP];
    uint16_t rx_head;
    uint16_t rx_tail;
    uint16_t rx_count;
    uint8_t tx_buf[EMU_UART_BUF_CAP];
    uint16_t tx_head;
    uint16_t tx_tail;
    uint16_t tx_count;
    bool thre_pending;
    bool irq_asserted;
    EmuUartTxFn tx_fn;
    void *tx_user;
    EmuIrqLineFn irq_fn;
    void *irq_user;
} EmuUart16550;

extern const EmuDevOps emu_uart16550_ops;

void emu_uart16550_init(EmuUart16550 *uart, uint16_t base_port, int irq, EmuUartTxFn tx_fn,
                        void *tx_user, EmuIrqLineFn irq_fn, void *irq_user);
void emu_uart16550_reset(EmuUart16550 *uart);
bool emu_uart16550_register(EmuUart16550 *uart, EmuBus *bus);
bool emu_uart16550_push_rx(EmuUart16550 *uart, uint8_t byte);
bool emu_uart16550_pop_tx(EmuUart16550 *uart, uint8_t *out);

#endif /* TATUM_EMU_UART16550_H */
