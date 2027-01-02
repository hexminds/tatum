/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_bus.h"

#include <string.h>

static uint32_t width_mask(int width) {
    if (width <= 1) {
        return 0xFFu;
    }
    if (width == 2) {
        return 0xFFFFu;
    }
    return 0xFFFFFFFFu;
}

static uint32_t bus_port_in_cb(void *user, uint16_t port, int width) {
    return emu_bus_port_in((EmuBus *)user, port, width);
}

static void bus_port_out_cb(void *user, uint16_t port, int width, uint32_t value) {
    emu_bus_port_out((EmuBus *)user, port, width, value);
}

static bool bus_mmio_read_cb(void *user, uint64_t addr, int width, uint32_t *out) {
    EmuBus *bus = (EmuBus *)user;
    size_t i;

    if (bus == NULL || out == NULL) {
        return false;
    }
    for (i = 0; i < bus->n_mmio; i++) {
        const EmuMmioRange *r = &bus->mmio[i];
        if (addr >= r->base && (addr - r->base) < r->size) {
            *out = emu_bus_mmio_read(bus, addr, width);
            return true;
        }
    }
    return false;
}

static bool bus_mmio_write_cb(void *user, uint64_t addr, int width, uint32_t value) {
    EmuBus *bus = (EmuBus *)user;
    size_t i;

    if (bus == NULL) {
        return false;
    }
    for (i = 0; i < bus->n_mmio; i++) {
        const EmuMmioRange *r = &bus->mmio[i];
        if (addr >= r->base && (addr - r->base) < r->size) {
            emu_bus_mmio_write(bus, addr, width, value);
            return true;
        }
    }
    return false;
}

void emu_bus_init(EmuBus *bus) {
    if (bus == NULL) {
        return;
    }
    memset(bus, 0, sizeof(*bus));
}

bool emu_bus_register_device(EmuBus *bus, const EmuDevOps *ops, void *user) {
    if (bus == NULL || ops == NULL || bus->n_devs >= EMU_BUS_MAX_DEVICES) {
        return false;
    }
    bus->devs[bus->n_devs].ops = ops;
    bus->devs[bus->n_devs].user = user;
    bus->n_devs++;
    return true;
}

bool emu_bus_register_port(EmuBus *bus, uint16_t base, uint16_t size, const EmuDevOps *ops,
                           void *user) {
    if (bus == NULL || ops == NULL || size == 0 || bus->n_ports >= EMU_BUS_MAX_PORT_RANGES) {
        return false;
    }
    bus->ports[bus->n_ports].base = base;
    bus->ports[bus->n_ports].size = size;
    bus->ports[bus->n_ports].ops = ops;
    bus->ports[bus->n_ports].user = user;
    bus->n_ports++;
    return true;
}

bool emu_bus_register_mmio(EmuBus *bus, uint64_t base, uint64_t size, const EmuDevOps *ops,
                           void *user) {
    if (bus == NULL || ops == NULL || size == 0 || bus->n_mmio >= EMU_BUS_MAX_MMIO_RANGES) {
        return false;
    }
    bus->mmio[bus->n_mmio].base = base;
    bus->mmio[bus->n_mmio].size = size;
    bus->mmio[bus->n_mmio].ops = ops;
    bus->mmio[bus->n_mmio].user = user;
    bus->n_mmio++;
    return true;
}

uint32_t emu_bus_port_in(EmuBus *bus, uint16_t port, int width) {
    uint32_t mask = width_mask(width);
    size_t i;

    if (bus == NULL) {
        return mask;
    }
    for (i = 0; i < bus->n_ports; i++) {
        const EmuPortRange *r = &bus->ports[i];
        if (port >= r->base && (uint32_t)(port - r->base) < (uint32_t)r->size) {
            if (r->ops != NULL && r->ops->read != NULL) {
                return r->ops->read(r->user, (uint64_t)(port - r->base), width) & mask;
            }
            return mask;
        }
    }
    return mask;
}

void emu_bus_port_out(EmuBus *bus, uint16_t port, int width, uint32_t value) {
    uint32_t mask = width_mask(width);
    size_t i;

    if (bus == NULL) {
        return;
    }
    for (i = 0; i < bus->n_ports; i++) {
        const EmuPortRange *r = &bus->ports[i];
        if (port >= r->base && (uint32_t)(port - r->base) < (uint32_t)r->size) {
            if (r->ops != NULL && r->ops->write != NULL) {
                r->ops->write(r->user, (uint64_t)(port - r->base), width, value & mask);
            }
            return;
        }
    }
}

uint32_t emu_bus_mmio_read(EmuBus *bus, uint64_t addr, int width) {
    uint32_t mask = width_mask(width);
    size_t i;

    if (bus == NULL) {
        return mask;
    }
    for (i = 0; i < bus->n_mmio; i++) {
        const EmuMmioRange *r = &bus->mmio[i];
        if (addr >= r->base && (addr - r->base) < r->size) {
            if (r->ops != NULL && r->ops->read != NULL) {
                return r->ops->read(r->user, addr - r->base, width) & mask;
            }
            return mask;
        }
    }
    return mask;
}

void emu_bus_mmio_write(EmuBus *bus, uint64_t addr, int width, uint32_t value) {
    uint32_t mask = width_mask(width);
    size_t i;

    if (bus == NULL) {
        return;
    }
    for (i = 0; i < bus->n_mmio; i++) {
        const EmuMmioRange *r = &bus->mmio[i];
        if (addr >= r->base && (addr - r->base) < r->size) {
            if (r->ops != NULL && r->ops->write != NULL) {
                r->ops->write(r->user, addr - r->base, width, value & mask);
            }
            return;
        }
    }
}

void emu_bus_tick(EmuBus *bus, uint64_t cycles) {
    size_t i;

    if (bus == NULL || cycles == 0) {
        return;
    }
    for (i = 0; i < bus->n_devs; i++) {
        if (bus->devs[i].ops != NULL && bus->devs[i].ops->tick != NULL) {
            bus->devs[i].ops->tick(bus->devs[i].user, cycles);
        }
    }
}

void emu_bus_reset(EmuBus *bus) {
    size_t i;

    if (bus == NULL) {
        return;
    }
    for (i = 0; i < bus->n_devs; i++) {
        if (bus->devs[i].ops != NULL && bus->devs[i].ops->reset != NULL) {
            bus->devs[i].ops->reset(bus->devs[i].user);
        }
    }
}

void emu_bus_attach(ExecCpu *cpu, EmuBus *bus) {
    if (cpu == NULL) {
        return;
    }
    if (bus == NULL) {
        exec_set_port_cb(cpu, NULL, NULL, NULL);
        return;
    }
    exec_set_port_cb(cpu, bus_port_in_cb, bus_port_out_cb, bus);
}

void emu_bus_attach_mmio(ExecCpu *cpu, EmuBus *bus) {
    if (cpu == NULL) {
        return;
    }
    if (bus == NULL) {
        exec_set_mmio_cb(cpu, NULL, NULL, NULL);
        return;
    }
    exec_set_mmio_cb(cpu, bus_mmio_read_cb, bus_mmio_write_cb, bus);
}
