/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room IDE/ATA PIO controller (ADR-0324 M5b).
 *
 * Strictly backed by caller-supplied memory buffers or explicit sector callbacks;
 * zero host filesystem passthrough, zero heap allocation, zero global state. */
#ifndef TATUM_EMU_IDE_H
#define TATUM_EMU_IDE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "emu_bus.h"

#define EMU_IDE_SECTOR_SIZE 512u
#define EMU_IDE_PRIMARY_CMD_BASE 0x1F0u
#define EMU_IDE_PRIMARY_CTRL_BASE 0x3F6u
#define EMU_IDE_PRIMARY_IRQ 14
#define EMU_IDE_SECONDARY_CMD_BASE 0x170u
#define EMU_IDE_SECONDARY_CTRL_BASE 0x376u
#define EMU_IDE_SECONDARY_IRQ 15

/* ATA status register bits */
#define EMU_IDE_SR_ERR 0x01u
#define EMU_IDE_SR_DRQ 0x08u
#define EMU_IDE_SR_DSC 0x10u
#define EMU_IDE_SR_DRDY 0x40u
#define EMU_IDE_SR_BSY 0x80u

/* ATA error register bits */
#define EMU_IDE_ER_ABRT 0x04u
#define EMU_IDE_ER_IDNF 0x10u

/* ATA device control register bits */
#define EMU_IDE_CTRL_NIEN 0x02u
#define EMU_IDE_CTRL_SRST 0x04u
#define EMU_IDE_CTRL_HOB 0x80u

typedef bool (*EmuIdeReadSectorFn)(void *user, uint64_t lba, uint8_t *out_512);
typedef bool (*EmuIdeWriteSectorFn)(void *user, uint64_t lba, const uint8_t *in_512);

typedef struct EmuIdeSectorOps {
    EmuIdeReadSectorFn read_sector;
    EmuIdeWriteSectorFn write_sector;
    void *user;
} EmuIdeSectorOps;

typedef struct EmuIdeDrive {
    bool present;
    uint64_t total_sectors;
    uint8_t *mem_buf; /* Optional caller-owned flat image */
    size_t mem_size;
    EmuIdeSectorOps sector_ops; /* Optional callback backend (used if mem_buf == NULL) */
    char model[41];
    char serial[21];
} EmuIdeDrive;

typedef struct EmuIde {
    uint16_t cmd_base;
    uint16_t ctrl_base;
    int irq_num;
    EmuIrqLineFn irq_fn;
    void *irq_user;

    EmuIdeDrive drives[2]; /* 0 = master, 1 = slave */
    uint8_t selected;

    /* Task-file registers (cur + prev for LBA48 HOB) */
    uint8_t feature;
    uint8_t feature_prev;
    uint8_t nsector;
    uint8_t nsector_prev;
    uint8_t lba_low;
    uint8_t lba_low_prev;
    uint8_t lba_mid;
    uint8_t lba_mid_prev;
    uint8_t lba_high;
    uint8_t lba_high_prev;
    uint8_t device;
    uint8_t status;
    uint8_t error;
    uint8_t dev_ctrl;

    /* PIO sector buffer state */
    uint8_t pio_buf[EMU_IDE_SECTOR_SIZE];
    uint32_t pio_offset;
    uint64_t xfer_lba;
    uint32_t xfer_remaining;
    bool xfer_write;
    bool xfer_lba48;
    bool xfer_identify;
    bool irq_asserted;
} EmuIde;

extern const EmuDevOps emu_ide_cmd_ops;
extern const EmuDevOps emu_ide_ctrl_ops;

void emu_ide_init(EmuIde *ide, uint16_t cmd_base, uint16_t ctrl_base, int irq_num,
                  EmuIrqLineFn irq_fn, void *irq_user);
void emu_ide_reset(EmuIde *ide);
bool emu_ide_register(EmuIde *ide, EmuBus *bus);

void emu_ide_attach_memory(EmuIde *ide, unsigned slot, uint8_t *buf, size_t size_bytes,
                           const char *model, const char *serial);
void emu_ide_attach_callbacks(EmuIde *ide, unsigned slot, uint64_t total_sectors,
                              const EmuIdeSectorOps *ops, const char *model, const char *serial);

#endif /* TATUM_EMU_IDE_H */
