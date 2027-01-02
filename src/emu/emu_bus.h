/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Deterministic headless PC peripheral bus (ADR-0324 M5a).
 *
 * Strictly pure C11 with zero global mutable state, zero heap allocation,
 * and zero host wall-clock access (INV-05, INV-08). One-way dependency:
 * tatum_emu may include exec.h for ExecCpu hook attachment, while tatum_asm
 * never references src/emu/. */
#ifndef TATUM_EMU_BUS_H
#define TATUM_EMU_BUS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "exec.h"

#define EMU_BUS_MAX_PORT_RANGES 32u
#define EMU_BUS_MAX_MMIO_RANGES 16u
#define EMU_BUS_MAX_DEVICES 16u

typedef void (*EmuIrqLineFn)(void *user, int irq, bool asserted);

typedef struct EmuDevOps {
    uint32_t (*read)(void *user, uint64_t offset, int width);
    void (*write)(void *user, uint64_t offset, int width, uint32_t value);
    void (*tick)(void *user, uint64_t cycles);
    void (*reset)(void *user);
} EmuDevOps;

typedef struct EmuPortRange {
    uint16_t base;
    uint16_t size;
    const EmuDevOps *ops;
    void *user;
} EmuPortRange;

typedef struct EmuMmioRange {
    uint64_t base;
    uint64_t size;
    const EmuDevOps *ops;
    void *user;
} EmuMmioRange;

typedef struct EmuDeviceSlot {
    const EmuDevOps *ops;
    void *user;
} EmuDeviceSlot;

typedef struct EmuBus {
    EmuPortRange ports[EMU_BUS_MAX_PORT_RANGES];
    size_t n_ports;
    EmuMmioRange mmio[EMU_BUS_MAX_MMIO_RANGES];
    size_t n_mmio;
    EmuDeviceSlot devs[EMU_BUS_MAX_DEVICES];
    size_t n_devs;
} EmuBus;

void emu_bus_init(EmuBus *bus);
bool emu_bus_register_device(EmuBus *bus, const EmuDevOps *ops, void *user);
bool emu_bus_register_port(EmuBus *bus, uint16_t base, uint16_t size, const EmuDevOps *ops,
                           void *user);
bool emu_bus_register_mmio(EmuBus *bus, uint64_t base, uint64_t size, const EmuDevOps *ops,
                           void *user);

uint32_t emu_bus_port_in(EmuBus *bus, uint16_t port, int width);
void emu_bus_port_out(EmuBus *bus, uint16_t port, int width, uint32_t value);
uint32_t emu_bus_mmio_read(EmuBus *bus, uint64_t addr, int width);
void emu_bus_mmio_write(EmuBus *bus, uint64_t addr, int width, uint32_t value);

void emu_bus_tick(EmuBus *bus, uint64_t cycles);
void emu_bus_reset(EmuBus *bus);

/* Attach bus port I/O handlers to an ExecCpu instance. Caller owns both. */
void emu_bus_attach(ExecCpu *cpu, EmuBus *bus);

/* Attach bus MMIO range dispatch to an ExecCpu instance (TC-562): guest memory
 * accesses whose address falls inside a registered MMIO range are routed to the
 * owning device; misses keep the ordinary memory path. Passing NULL for bus
 * clears the callbacks. Caller owns both. */
void emu_bus_attach_mmio(ExecCpu *cpu, EmuBus *bus);

#endif /* TATUM_EMU_BUS_H */
