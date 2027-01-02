/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_uart16550.h"

#include <string.h>

#define UART_LSR_DR 0x01u
#define UART_LSR_THRE 0x20u
#define UART_LSR_TEMT 0x40u

#define UART_IER_RDI 0x01u
#define UART_IER_THRI 0x02u

#define UART_MCR_LOOP 0x10u

static void uart_update_irq(EmuUart16550 *u) {
    bool want_irq = false;

    if ((u->ier & UART_IER_RDI) != 0 && u->rx_count > 0) {
        u->iir = 0x04u; /* Received data available */
        want_irq = true;
    } else if ((u->ier & UART_IER_THRI) != 0 && u->thre_pending) {
        u->iir = 0x02u; /* THR empty */
        want_irq = true;
    } else {
        u->iir = 0x01u; /* No interrupt pending */
    }

    if ((u->fcr & 0x01u) != 0) {
        u->iir |= 0xC0u;
    }

    if (want_irq != u->irq_asserted) {
        u->irq_asserted = want_irq;
        if (u->irq_fn != NULL) {
            u->irq_fn(u->irq_user, u->irq, want_irq);
        }
    }
}

static bool uart_rx_pop(EmuUart16550 *u, uint8_t *out) {
    if (u->rx_count == 0) {
        return false;
    }
    *out = u->rx_buf[u->rx_head];
    u->rx_head = (uint16_t)((u->rx_head + 1u) % EMU_UART_BUF_CAP);
    u->rx_count--;
    if (u->rx_count == 0) {
        u->lsr &= (uint8_t)(~UART_LSR_DR & 0xFFu);
    }
    return true;
}

static void uart_tx_push(EmuUart16550 *u, uint8_t b) {
    if (u->tx_count < EMU_UART_BUF_CAP) {
        u->tx_buf[u->tx_tail] = b;
        u->tx_tail = (uint16_t)((u->tx_tail + 1u) % EMU_UART_BUF_CAP);
        u->tx_count++;
    }
    if (u->tx_fn != NULL) {
        u->tx_fn(u->tx_user, b);
    }
}

static uint32_t uart_read(void *user, uint64_t offset, int width) {
    EmuUart16550 *u = (EmuUart16550 *)user;
    uint8_t ret = 0;

    (void)width;
    switch (offset) {
    case 0:
        if ((u->lcr & 0x80u) != 0) {
            return u->dll;
        }
        (void)uart_rx_pop(u, &ret);
        uart_update_irq(u);
        return ret;
    case 1:
        if ((u->lcr & 0x80u) != 0) {
            return u->dlm;
        }
        return u->ier;
    case 2:
        ret = u->iir;
        if ((ret & 0x0Fu) == 0x02u) {
            u->thre_pending = false;
            uart_update_irq(u);
        }
        return ret;
    case 3:
        return u->lcr;
    case 4:
        return u->mcr;
    case 5:
        return u->lsr;
    case 6:
        return u->msr;
    case 7:
        return u->scr;
    default:
        return 0xFFu;
    }
}

static void uart_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuUart16550 *u = (EmuUart16550 *)user;
    uint8_t b = (uint8_t)(value & 0xFFu);

    (void)width;
    switch (offset) {
    case 0:
        if ((u->lcr & 0x80u) != 0) {
            u->dll = b;
            return;
        }
        if ((u->mcr & UART_MCR_LOOP) != 0) {
            (void)emu_uart16550_push_rx(u, b);
        } else {
            uart_tx_push(u, b);
        }
        u->lsr |= (uint8_t)(UART_LSR_THRE | UART_LSR_TEMT);
        u->thre_pending = true;
        uart_update_irq(u);
        break;
    case 1:
        if ((u->lcr & 0x80u) != 0) {
            u->dlm = b;
            return;
        }
        u->ier = (uint8_t)(b & 0x0Fu);
        if ((u->ier & UART_IER_THRI) != 0) {
            u->thre_pending = true;
        }
        uart_update_irq(u);
        break;
    case 2:
        u->fcr = (uint8_t)(b & 0xC1u);
        if ((b & 0x02u) != 0) {
            u->rx_head = u->rx_tail = u->rx_count = 0;
            u->lsr &= (uint8_t)(~UART_LSR_DR & 0xFFu);
        }
        if ((b & 0x04u) != 0) {
            u->tx_head = u->tx_tail = u->tx_count = 0;
        }
        uart_update_irq(u);
        break;
    case 3:
        u->lcr = b;
        break;
    case 4:
        u->mcr = (uint8_t)(b & 0x1Fu);
        break;
    case 5:
    case 6:
        break;
    case 7:
        u->scr = b;
        break;
    default:
        break;
    }
}

static void uart_reset_op(void *user) { emu_uart16550_reset((EmuUart16550 *)user); }

const EmuDevOps emu_uart16550_ops = {
    uart_read,
    uart_write,
    NULL,
    uart_reset_op,
};

void emu_uart16550_init(EmuUart16550 *uart, uint16_t base_port, int irq, EmuUartTxFn tx_fn,
                        void *tx_user, EmuIrqLineFn irq_fn, void *irq_user) {
    if (uart == NULL) {
        return;
    }
    memset(uart, 0, sizeof(*uart));
    uart->base_port = base_port != 0 ? base_port : 0x3F8u;
    uart->irq = irq;
    uart->tx_fn = tx_fn;
    uart->tx_user = tx_user;
    uart->irq_fn = irq_fn;
    uart->irq_user = irq_user;
    emu_uart16550_reset(uart);
}

void emu_uart16550_reset(EmuUart16550 *uart) {
    if (uart == NULL) {
        return;
    }
    uart->ier = 0;
    uart->iir = 0x01u;
    uart->fcr = 0;
    uart->lcr = 0;
    uart->mcr = 0;
    uart->lsr = (uint8_t)(UART_LSR_THRE | UART_LSR_TEMT);
    uart->msr = 0;
    uart->scr = 0;
    uart->dll = 0;
    uart->dlm = 0;
    uart->rx_head = uart->rx_tail = uart->rx_count = 0;
    uart->tx_head = uart->tx_tail = uart->tx_count = 0;
    uart->thre_pending = false;
    uart->irq_asserted = false;
}

bool emu_uart16550_register(EmuUart16550 *uart, EmuBus *bus) {
    if (uart == NULL || bus == NULL) {
        return false;
    }
    if (!emu_bus_register_device(bus, &emu_uart16550_ops, uart)) {
        return false;
    }
    return emu_bus_register_port(bus, uart->base_port, 8u, &emu_uart16550_ops, uart);
}

bool emu_uart16550_push_rx(EmuUart16550 *uart, uint8_t byte) {
    if (uart == NULL || uart->rx_count >= EMU_UART_BUF_CAP) {
        return false;
    }
    uart->rx_buf[uart->rx_tail] = byte;
    uart->rx_tail = (uint16_t)((uart->rx_tail + 1u) % EMU_UART_BUF_CAP);
    uart->rx_count++;
    uart->lsr |= UART_LSR_DR;
    uart_update_irq(uart);
    return true;
}

bool emu_uart16550_pop_tx(EmuUart16550 *uart, uint8_t *out) {
    if (uart == NULL || out == NULL || uart->tx_count == 0) {
        return false;
    }
    *out = uart->tx_buf[uart->tx_head];
    uart->tx_head = (uint16_t)((uart->tx_head + 1u) % EMU_UART_BUF_CAP);
    uart->tx_count--;
    return true;
}
