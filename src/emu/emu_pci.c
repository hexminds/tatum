/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room PCI Local Bus Type-1 configuration space (ADR-0324 M5b). */
#include "emu_pci.h"

#include <string.h>

static EmuPciDevice *pci_find_mut(EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func) {
    size_t i;

    for (i = 0; i < pci->n_devices; i++) {
        EmuPciDevice *d = &pci->devices[i];
        if (d->present && d->bus == bus && d->dev == dev && d->func == func) {
            return d;
        }
    }
    return NULL;
}

static const EmuPciDevice *pci_find_const(const EmuPciBus *pci, uint8_t bus, uint8_t dev,
                                          uint8_t func) {
    size_t i;

    for (i = 0; i < pci->n_devices; i++) {
        const EmuPciDevice *d = &pci->devices[i];
        if (d->present && d->bus == bus && d->dev == dev && d->func == func) {
            return d;
        }
    }
    return NULL;
}

static uint32_t pci_open_bus(int width) {
    if (width == 1) {
        return 0xFFu;
    }
    if (width == 2) {
        return 0xFFFFu;
    }
    return 0xFFFFFFFFu;
}

static void pci_addr_decode(uint32_t addr, uint8_t *bus, uint8_t *dev, uint8_t *func,
                            uint8_t *offset) {
    *bus = (uint8_t)((addr >> 16) & 0xFFu);
    *dev = (uint8_t)((addr >> 11) & 0x1Fu);
    *func = (uint8_t)((addr >> 8) & 0x07u);
    *offset = (uint8_t)(addr & 0xFCu);
}

static uint32_t pci_addr_read(void *user, uint64_t offset, int width) {
    const EmuPciBus *pci = (const EmuPciBus *)user;
    uint32_t mask = (width == 1) ? 0xFFu : ((width == 2) ? 0xFFFFu : 0xFFFFFFFFu);
    (void)offset;

    return pci->config_addr & mask;
}

static void pci_addr_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPciBus *pci = (EmuPciBus *)user;
    (void)offset;

    if (width == 4) {
        pci->config_addr = value;
    } else if (width == 2) {
        pci->config_addr = (pci->config_addr & 0xFFFF0000u) | (value & 0xFFFFu);
    } else if (width == 1) {
        pci->config_addr = (pci->config_addr & 0xFFFFFF00u) | (value & 0xFFu);
    }
}

static uint32_t pci_data_read(void *user, uint64_t offset, int width) {
    const EmuPciBus *pci = (const EmuPciBus *)user;
    uint8_t bus, dev, func, reg;

    if ((pci->config_addr & 0x80000000u) == 0u) {
        return pci_open_bus(width);
    }
    pci_addr_decode(pci->config_addr, &bus, &dev, &func, &reg);
    reg = (uint8_t)(reg + (offset & 0x03u));
    return emu_pci_config_read(pci, bus, dev, func, reg, width);
}

static void pci_data_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuPciBus *pci = (EmuPciBus *)user;
    uint8_t bus, dev, func, reg;

    if ((pci->config_addr & 0x80000000u) == 0u) {
        return;
    }
    pci_addr_decode(pci->config_addr, &bus, &dev, &func, &reg);
    reg = (uint8_t)(reg + (offset & 0x03u));
    emu_pci_config_write(pci, bus, dev, func, reg, width, value);
}

static void pci_reset_fn(void *user) { emu_pci_reset((EmuPciBus *)user); }

const EmuDevOps emu_pci_addr_ops = {pci_addr_read, pci_addr_write, NULL, pci_reset_fn};
const EmuDevOps emu_pci_data_ops = {pci_data_read, pci_data_write, NULL, NULL};

void emu_pci_init(EmuPciBus *pci) { memset(pci, 0, sizeof(*pci)); }

void emu_pci_reset(EmuPciBus *pci) { pci->config_addr = 0u; }

bool emu_pci_register(EmuPciBus *pci, EmuBus *bus) {
    if (!emu_bus_register_device(bus, &emu_pci_addr_ops, pci)) {
        return false;
    }
    if (!emu_bus_register_port(bus, EMU_PCI_CONFIG_ADDR_PORT, 4u, &emu_pci_addr_ops, pci)) {
        return false;
    }
    if (!emu_bus_register_port(bus, EMU_PCI_CONFIG_DATA_PORT, 4u, &emu_pci_data_ops, pci)) {
        return false;
    }
    return true;
}

EmuPciDevice *emu_pci_add_device(EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func,
                                 uint16_t vendor_id, uint16_t device_id, uint8_t class_code,
                                 uint8_t subclass, uint8_t prog_if, uint8_t header_type) {
    EmuPciDevice *d;

    if (pci->n_devices >= EMU_PCI_MAX_DEVICES) {
        return NULL;
    }
    if (pci_find_mut(pci, bus, dev, func) != NULL) {
        return NULL;
    }
    d = &pci->devices[pci->n_devices++];
    memset(d, 0, sizeof(*d));
    d->present = true;
    d->bus = bus;
    d->dev = dev;
    d->func = func;
    d->config[0x00u] = (uint8_t)(vendor_id & 0xFFu);
    d->config[0x01u] = (uint8_t)((vendor_id >> 8) & 0xFFu);
    d->config[0x02u] = (uint8_t)(device_id & 0xFFu);
    d->config[0x03u] = (uint8_t)((device_id >> 8) & 0xFFu);
    d->config[0x09u] = prog_if;
    d->config[0x0Au] = subclass;
    d->config[0x0Bu] = class_code;
    d->config[0x0Eu] = header_type;
    return d;
}

bool emu_pci_set_bar(EmuPciDevice *pdev, unsigned index, uint32_t base, uint32_t size, bool is_io,
                     uint32_t type_bits) {
    uint32_t mask;
    uint32_t val;
    size_t off;

    if (!pdev || index >= EMU_PCI_NUM_BARS || size == 0u || (size & (size - 1u)) != 0u) {
        return false;
    }
    mask = ~(size - 1u);
    if (is_io) {
        type_bits = (type_bits & 0x03u) | 0x01u;
        mask &= 0xFFFFFFFCu;
    } else {
        type_bits &= 0x0Eu;
        mask &= 0xFFFFFFF0u;
    }
    pdev->bar_mask[index] = mask;
    pdev->bar_type[index] = type_bits;
    val = (base & mask) | type_bits;
    off = 0x10u + (size_t)index * 4u;
    pdev->config[off + 0u] = (uint8_t)(val & 0xFFu);
    pdev->config[off + 1u] = (uint8_t)((val >> 8) & 0xFFu);
    pdev->config[off + 2u] = (uint8_t)((val >> 16) & 0xFFu);
    pdev->config[off + 3u] = (uint8_t)((val >> 24) & 0xFFu);
    return true;
}

uint32_t emu_pci_config_read(const EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func,
                             uint8_t offset, int width) {
    const EmuPciDevice *d = pci_find_const(pci, bus, dev, func);
    uint32_t val = 0u;
    int i;

    if (!d) {
        return pci_open_bus(width);
    }
    if (d->read_fn) {
        return d->read_fn(d->user, offset, width);
    }
    for (i = 0; i < width && i < 4; i++) {
        size_t pos = (size_t)offset + (size_t)i;
        uint8_t b = (pos < EMU_PCI_CONFIG_SIZE) ? d->config[pos] : 0xFFu;
        val |= (uint32_t)b << (i * 8);
    }
    return val;
}

void emu_pci_config_write(EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset,
                          int width, uint32_t value) {
    EmuPciDevice *d = pci_find_mut(pci, bus, dev, func);
    int i;

    if (!d) {
        return;
    }
    if (d->write_fn) {
        d->write_fn(d->user, offset, width, value);
        return;
    }
    /* Ignore writes to read-only Vendor/Device ID bytes (0x00..0x03). */
    if (offset < 0x04u) {
        return;
    }
    /* BAR size-mask probing on aligned 32-bit BAR writes (0x10..0x27). */
    if (width == 4 && offset >= 0x10u && offset < 0x28u && ((offset & 0x03u) == 0u)) {
        unsigned bar_idx = (unsigned)((offset - 0x10u) / 4u);
        if (d->bar_mask[bar_idx] != 0u) {
            uint32_t masked = (value & d->bar_mask[bar_idx]) | d->bar_type[bar_idx];
            d->config[offset + 0u] = (uint8_t)(masked & 0xFFu);
            d->config[offset + 1u] = (uint8_t)((masked >> 8) & 0xFFu);
            d->config[offset + 2u] = (uint8_t)((masked >> 16) & 0xFFu);
            d->config[offset + 3u] = (uint8_t)((masked >> 24) & 0xFFu);
            return;
        }
    }
    for (i = 0; i < width && i < 4; i++) {
        size_t pos = (size_t)offset + (size_t)i;
        if (pos < EMU_PCI_CONFIG_SIZE) {
            d->config[pos] = (uint8_t)((value >> (i * 8)) & 0xFFu);
        }
    }
}
