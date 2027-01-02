/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room PCI Local Bus Type-1 configuration space (ADR-0324 M5b).
 *
 * Implements CONFIG_ADDRESS (0xCF8) and CONFIG_DATA (0xCFC-0xCFF) with
 * fixed-capacity device slots, 256-byte config space, and BAR size probing. */
#ifndef TATUM_EMU_PCI_H
#define TATUM_EMU_PCI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "emu_bus.h"

#define EMU_PCI_CONFIG_ADDR_PORT 0xCF8u
#define EMU_PCI_CONFIG_DATA_PORT 0xCFCu
#define EMU_PCI_MAX_DEVICES 8u
#define EMU_PCI_CONFIG_SIZE 256u
#define EMU_PCI_NUM_BARS 6u

typedef uint32_t (*EmuPciCfgReadFn)(void *user, uint8_t offset, int width);
typedef void (*EmuPciCfgWriteFn)(void *user, uint8_t offset, int width, uint32_t value);

typedef struct EmuPciDevice {
    bool present;
    uint8_t bus;
    uint8_t dev;
    uint8_t func;
    uint8_t config[EMU_PCI_CONFIG_SIZE];
    uint32_t bar_mask[EMU_PCI_NUM_BARS];
    uint32_t bar_type[EMU_PCI_NUM_BARS]; /* low attribute bits (e.g. I/O=1, MEM64/prefetch) */
    EmuPciCfgReadFn read_fn;
    EmuPciCfgWriteFn write_fn;
    void *user;
} EmuPciDevice;

typedef struct EmuPciBus {
    uint32_t config_addr;
    EmuPciDevice devices[EMU_PCI_MAX_DEVICES];
    size_t n_devices;
} EmuPciBus;

extern const EmuDevOps emu_pci_addr_ops;
extern const EmuDevOps emu_pci_data_ops;

void emu_pci_init(EmuPciBus *pci);
void emu_pci_reset(EmuPciBus *pci);
bool emu_pci_register(EmuPciBus *pci, EmuBus *bus);

EmuPciDevice *emu_pci_add_device(EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func,
                                 uint16_t vendor_id, uint16_t device_id, uint8_t class_code,
                                 uint8_t subclass, uint8_t prog_if, uint8_t header_type);
bool emu_pci_set_bar(EmuPciDevice *pdev, unsigned index, uint32_t base, uint32_t size, bool is_io,
                     uint32_t type_bits);

uint32_t emu_pci_config_read(const EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func,
                             uint8_t offset, int width);
void emu_pci_config_write(EmuPciBus *pci, uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset,
                          int width, uint32_t value);

#endif /* TATUM_EMU_PCI_H */
