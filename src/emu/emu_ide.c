/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room IDE/ATA PIO controller (ADR-0324 M5b). */
#include "emu_ide.h"

#include <string.h>

static void ide_set_irq(EmuIde *ide, bool asserted) {
    if (asserted && (ide->dev_ctrl & EMU_IDE_CTRL_NIEN) != 0u) {
        return;
    }
    ide->irq_asserted = asserted;
    if (ide->irq_fn) {
        ide->irq_fn(ide->irq_user, ide->irq_num, asserted);
    }
}

static void ide_copy_padded(char *dst, size_t dst_cap, const char *src) {
    size_t len = src ? strlen(src) : 0u;
    size_t i;

    for (i = 0; i < dst_cap; i++) {
        dst[i] = (i < len) ? src[i] : ' ';
    }
    dst[dst_cap] = '\0';
}

static void ide_put_str_swapped(uint8_t *buf, size_t word_off, const char *str, size_t num_words) {
    size_t i;
    size_t base = word_off * 2u;
    size_t len = str ? strlen(str) : 0u;

    for (i = 0; i < num_words * 2u; i += 2u) {
        uint8_t c0 = (i < len) ? (uint8_t)str[i] : (uint8_t)' ';
        uint8_t c1 = (i + 1u < len) ? (uint8_t)str[i + 1u] : (uint8_t)' ';
        buf[base + i] = c1;
        buf[base + i + 1u] = c0;
    }
}

static void ide_put_u16(uint8_t *buf, size_t word_off, uint16_t val) {
    buf[word_off * 2u] = (uint8_t)(val & 0xFFu);
    buf[word_off * 2u + 1u] = (uint8_t)((val >> 8) & 0xFFu);
}

static bool ide_read_backing(const EmuIdeDrive *d, uint64_t lba, uint8_t *out_512) {
    if (!d->present || lba >= d->total_sectors) {
        return false;
    }
    if (d->mem_buf) {
        size_t off = (size_t)(lba * EMU_IDE_SECTOR_SIZE);
        if (off + EMU_IDE_SECTOR_SIZE > d->mem_size) {
            return false;
        }
        memcpy(out_512, d->mem_buf + off, EMU_IDE_SECTOR_SIZE);
        return true;
    }
    if (d->sector_ops.read_sector) {
        return d->sector_ops.read_sector(d->sector_ops.user, lba, out_512);
    }
    return false;
}

static bool ide_write_backing(EmuIdeDrive *d, uint64_t lba, const uint8_t *in_512) {
    if (!d->present || lba >= d->total_sectors) {
        return false;
    }
    if (d->mem_buf) {
        size_t off = (size_t)(lba * EMU_IDE_SECTOR_SIZE);
        if (off + EMU_IDE_SECTOR_SIZE > d->mem_size) {
            return false;
        }
        memcpy(d->mem_buf + off, in_512, EMU_IDE_SECTOR_SIZE);
        return true;
    }
    if (d->sector_ops.write_sector) {
        return d->sector_ops.write_sector(d->sector_ops.user, lba, in_512);
    }
    return false;
}

static void ide_abort(EmuIde *ide) {
    ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC | EMU_IDE_SR_ERR);
    ide->error = EMU_IDE_ER_ABRT;
    ide->xfer_remaining = 0u;
    ide->xfer_identify = false;
    ide_set_irq(ide, true);
}

static uint64_t ide_get_lba(const EmuIde *ide, bool lba48) {
    if (lba48) {
        return (uint64_t)ide->lba_low | ((uint64_t)ide->lba_mid << 8) |
               ((uint64_t)ide->lba_high << 16) | ((uint64_t)ide->lba_low_prev << 24) |
               ((uint64_t)ide->lba_mid_prev << 32) | ((uint64_t)ide->lba_high_prev << 40);
    }
    return (uint64_t)ide->lba_low | ((uint64_t)ide->lba_mid << 8) |
           ((uint64_t)ide->lba_high << 16) | ((uint64_t)(ide->device & 0x0Fu) << 24);
}

static uint32_t ide_get_count(const EmuIde *ide, bool lba48) {
    if (lba48) {
        uint32_t c = (uint32_t)ide->nsector | ((uint32_t)ide->nsector_prev << 8);
        return (c == 0u) ? 65536u : c;
    }
    return (ide->nsector == 0u) ? 256u : (uint32_t)ide->nsector;
}

static void ide_build_identify(EmuIde *ide, const EmuIdeDrive *d) {
    uint32_t lba28 = (d->total_sectors > 0x0FFFFFFFu) ? 0x0FFFFFFFu : (uint32_t)d->total_sectors;

    memset(ide->pio_buf, 0, sizeof(ide->pio_buf));
    ide_put_u16(ide->pio_buf, 0u, 0x0040u); /* fixed disk */
    ide_put_str_swapped(ide->pio_buf, 10u, d->serial, 10u);
    ide_put_str_swapped(ide->pio_buf, 27u, d->model, 20u);
    ide_put_u16(ide->pio_buf, 49u, 0x0200u); /* LBA supported */
    ide_put_u16(ide->pio_buf, 60u, (uint16_t)(lba28 & 0xFFFFu));
    ide_put_u16(ide->pio_buf, 61u, (uint16_t)((lba28 >> 16) & 0xFFFFu));
    ide_put_u16(ide->pio_buf, 83u, 0x4400u); /* LBA48 supported */
    ide_put_u16(ide->pio_buf, 100u, (uint16_t)(d->total_sectors & 0xFFFFu));
    ide_put_u16(ide->pio_buf, 101u, (uint16_t)((d->total_sectors >> 16) & 0xFFFFu));
    ide_put_u16(ide->pio_buf, 102u, (uint16_t)((d->total_sectors >> 32) & 0xFFFFu));
    ide_put_u16(ide->pio_buf, 103u, (uint16_t)((d->total_sectors >> 48) & 0xFFFFu));
}

static void ide_exec_cmd(EmuIde *ide, uint8_t cmd) {
    EmuIdeDrive *d = &ide->drives[ide->selected & 1u];

    if (!d->present) {
        ide_abort(ide);
        return;
    }

    ide->error = 0u;
    ide->xfer_identify = false;
    ide->xfer_write = false;
    ide->xfer_lba48 = false;
    ide->pio_offset = 0u;

    switch (cmd) {
    case 0xECu: /* IDENTIFY DEVICE */
        ide_build_identify(ide, d);
        ide->xfer_remaining = 1u;
        ide->xfer_identify = true;
        ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC | EMU_IDE_SR_DRQ);
        ide_set_irq(ide, true);
        break;
    case 0x20u: /* READ SECTORS (28-bit) */
    case 0x21u:
    case 0x24u: /* READ SECTORS EXT (48-bit) */ {
        bool lba48 = (cmd == 0x24u);
        uint64_t lba = ide_get_lba(ide, lba48);
        uint32_t count = ide_get_count(ide, lba48);
        if (!ide_read_backing(d, lba, ide->pio_buf)) {
            ide_abort(ide);
            return;
        }
        ide->xfer_lba = lba;
        ide->xfer_remaining = count;
        ide->xfer_write = false;
        ide->xfer_lba48 = lba48;
        ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC | EMU_IDE_SR_DRQ);
        ide_set_irq(ide, true);
        break;
    }
    case 0x30u: /* WRITE SECTORS (28-bit) */
    case 0x31u:
    case 0x34u: /* WRITE SECTORS EXT (48-bit) */ {
        bool lba48 = (cmd == 0x34u);
        uint64_t lba = ide_get_lba(ide, lba48);
        uint32_t count = ide_get_count(ide, lba48);
        if (lba >= d->total_sectors) {
            ide_abort(ide);
            return;
        }
        ide->xfer_lba = lba;
        ide->xfer_remaining = count;
        ide->xfer_write = true;
        ide->xfer_lba48 = lba48;
        ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC | EMU_IDE_SR_DRQ);
        break;
    }
    case 0xE7u: /* FLUSH CACHE */
    case 0xEAu: /* FLUSH CACHE EXT */
    case 0xEFu: /* SET FEATURES */
        ide->xfer_remaining = 0u;
        ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC);
        ide_set_irq(ide, true);
        break;
    default:
        ide_abort(ide);
        break;
    }
}

static uint32_t ide_data_read(EmuIde *ide, int width) {
    uint32_t val = 0u;
    int i;

    if ((ide->status & EMU_IDE_SR_DRQ) == 0u || ide->xfer_write) {
        return 0u;
    }
    for (i = 0; i < width && i < 4; i++) {
        if (ide->pio_offset < EMU_IDE_SECTOR_SIZE) {
            val |= (uint32_t)ide->pio_buf[ide->pio_offset++] << (i * 8);
        }
    }
    if (ide->pio_offset >= EMU_IDE_SECTOR_SIZE) {
        ide->pio_offset = 0u;
        if (ide->xfer_remaining > 0u) {
            ide->xfer_remaining--;
        }
        if (ide->xfer_remaining == 0u || ide->xfer_identify) {
            ide->xfer_identify = false;
            ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC);
        } else {
            EmuIdeDrive *d = &ide->drives[ide->selected & 1u];
            ide->xfer_lba++;
            if (!ide_read_backing(d, ide->xfer_lba, ide->pio_buf)) {
                ide_abort(ide);
            } else {
                ide_set_irq(ide, true);
            }
        }
    }
    return val;
}

static void ide_data_write(EmuIde *ide, int width, uint32_t value) {
    int i;

    if ((ide->status & EMU_IDE_SR_DRQ) == 0u || !ide->xfer_write) {
        return;
    }
    for (i = 0; i < width && i < 4; i++) {
        if (ide->pio_offset < EMU_IDE_SECTOR_SIZE) {
            ide->pio_buf[ide->pio_offset++] = (uint8_t)((value >> (i * 8)) & 0xFFu);
        }
    }
    if (ide->pio_offset >= EMU_IDE_SECTOR_SIZE) {
        EmuIdeDrive *d = &ide->drives[ide->selected & 1u];
        ide->pio_offset = 0u;
        if (!ide_write_backing(d, ide->xfer_lba, ide->pio_buf)) {
            ide_abort(ide);
            return;
        }
        if (ide->xfer_remaining > 0u) {
            ide->xfer_remaining--;
        }
        if (ide->xfer_remaining == 0u) {
            ide->xfer_write = false;
            ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC);
        } else {
            ide->xfer_lba++;
        }
        ide_set_irq(ide, true);
    }
}

static uint32_t ide_cmd_read(void *user, uint64_t offset, int width) {
    EmuIde *ide = (EmuIde *)user;
    bool hob = (ide->dev_ctrl & EMU_IDE_CTRL_HOB) != 0u;

    switch (offset) {
    case 0u:
        return ide_data_read(ide, width);
    case 1u:
        return ide->error;
    case 2u:
        return hob ? ide->nsector_prev : ide->nsector;
    case 3u:
        return hob ? ide->lba_low_prev : ide->lba_low;
    case 4u:
        return hob ? ide->lba_mid_prev : ide->lba_mid;
    case 5u:
        return hob ? ide->lba_high_prev : ide->lba_high;
    case 6u:
        return ide->device;
    case 7u:
        /* Reading regular Status clears the pending IRQ. */
        if (ide->irq_asserted) {
            ide_set_irq(ide, false);
        }
        return ide->status;
    default:
        return 0xFFu;
    }
}

static void ide_cmd_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuIde *ide = (EmuIde *)user;
    uint8_t v = (uint8_t)(value & 0xFFu);

    switch (offset) {
    case 0u:
        ide_data_write(ide, width, value);
        break;
    case 1u:
        ide->feature_prev = ide->feature;
        ide->feature = v;
        break;
    case 2u:
        ide->nsector_prev = ide->nsector;
        ide->nsector = v;
        break;
    case 3u:
        ide->lba_low_prev = ide->lba_low;
        ide->lba_low = v;
        break;
    case 4u:
        ide->lba_mid_prev = ide->lba_mid;
        ide->lba_mid = v;
        break;
    case 5u:
        ide->lba_high_prev = ide->lba_high;
        ide->lba_high = v;
        break;
    case 6u:
        ide->device = v;
        ide->selected = (uint8_t)((v >> 4) & 1u);
        if (ide->drives[ide->selected].present) {
            ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC);
        } else {
            ide->status = 0u;
        }
        break;
    case 7u:
        ide_exec_cmd(ide, v);
        break;
    default:
        break;
    }
}

static uint32_t ide_ctrl_read(void *user, uint64_t offset, int width) {
    const EmuIde *ide = (const EmuIde *)user;
    (void)offset;
    (void)width;

    /* Alternate Status does NOT clear IRQ. */
    return ide->status;
}

static void ide_ctrl_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuIde *ide = (EmuIde *)user;
    uint8_t v = (uint8_t)(value & 0xFFu);
    bool prev_srst = (ide->dev_ctrl & EMU_IDE_CTRL_SRST) != 0u;
    bool new_srst = (v & EMU_IDE_CTRL_SRST) != 0u;
    (void)offset;
    (void)width;

    ide->dev_ctrl = v;
    if (new_srst && !prev_srst) {
        ide->status = EMU_IDE_SR_BSY;
        ide->xfer_remaining = 0u;
        ide->xfer_identify = false;
        ide->xfer_write = false;
        ide_set_irq(ide, false);
    } else if (!new_srst && prev_srst) {
        ide->error = 0x01u;
        ide->nsector = 1u;
        ide->lba_low = 1u;
        ide->lba_mid = 0u;
        ide->lba_high = 0u;
        ide->device = 0u;
        ide->selected = 0u;
        ide->status = ide->drives[0].present ? (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC) : 0u;
    }
}

static void ide_reset_fn(void *user) { emu_ide_reset((EmuIde *)user); }

const EmuDevOps emu_ide_cmd_ops = {ide_cmd_read, ide_cmd_write, NULL, ide_reset_fn};
const EmuDevOps emu_ide_ctrl_ops = {ide_ctrl_read, ide_ctrl_write, NULL, NULL};

void emu_ide_init(EmuIde *ide, uint16_t cmd_base, uint16_t ctrl_base, int irq_num,
                  EmuIrqLineFn irq_fn, void *irq_user) {
    memset(ide, 0, sizeof(*ide));
    ide->cmd_base = cmd_base;
    ide->ctrl_base = ctrl_base;
    ide->irq_num = irq_num;
    ide->irq_fn = irq_fn;
    ide->irq_user = irq_user;
    emu_ide_reset(ide);
}

void emu_ide_reset(EmuIde *ide) {
    ide->feature = 0u;
    ide->feature_prev = 0u;
    ide->nsector = 1u;
    ide->nsector_prev = 0u;
    ide->lba_low = 1u;
    ide->lba_low_prev = 0u;
    ide->lba_mid = 0u;
    ide->lba_mid_prev = 0u;
    ide->lba_high = 0u;
    ide->lba_high_prev = 0u;
    ide->device = 0u;
    ide->selected = 0u;
    ide->error = 0x01u;
    ide->dev_ctrl = 0u;
    ide->pio_offset = 0u;
    ide->xfer_lba = 0u;
    ide->xfer_remaining = 0u;
    ide->xfer_write = false;
    ide->xfer_lba48 = false;
    ide->xfer_identify = false;
    ide->status = ide->drives[0].present ? (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC) : 0u;
    ide_set_irq(ide, false);
}

bool emu_ide_register(EmuIde *ide, EmuBus *bus) {
    if (!emu_bus_register_device(bus, &emu_ide_cmd_ops, ide)) {
        return false;
    }
    if (!emu_bus_register_port(bus, ide->cmd_base, 8u, &emu_ide_cmd_ops, ide)) {
        return false;
    }
    if (!emu_bus_register_port(bus, ide->ctrl_base, 1u, &emu_ide_ctrl_ops, ide)) {
        return false;
    }
    return true;
}

void emu_ide_attach_memory(EmuIde *ide, unsigned slot, uint8_t *buf, size_t size_bytes,
                           const char *model, const char *serial) {
    EmuIdeDrive *d;

    if (!ide || slot >= 2u || !buf) {
        return;
    }
    d = &ide->drives[slot];
    memset(d, 0, sizeof(*d));
    d->present = true;
    d->mem_buf = buf;
    d->mem_size = size_bytes;
    d->total_sectors = (uint64_t)(size_bytes / EMU_IDE_SECTOR_SIZE);
    ide_copy_padded(d->model, 40u, model ? model : "TATUM VIRTUAL DISK");
    ide_copy_padded(d->serial, 20u, serial ? serial : "TATUM000000000000000");
    if (ide->selected == slot) {
        ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC);
    }
}

void emu_ide_attach_callbacks(EmuIde *ide, unsigned slot, uint64_t total_sectors,
                              const EmuIdeSectorOps *ops, const char *model, const char *serial) {
    EmuIdeDrive *d;

    if (!ide || slot >= 2u || !ops) {
        return;
    }
    d = &ide->drives[slot];
    memset(d, 0, sizeof(*d));
    d->present = true;
    d->total_sectors = total_sectors;
    d->sector_ops = *ops;
    ide_copy_padded(d->model, 40u, model ? model : "TATUM VIRTUAL DISK");
    ide_copy_padded(d->serial, 20u, serial ? serial : "TATUM000000000000000");
    if (ide->selected == slot) {
        ide->status = (uint8_t)(EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC);
    }
}
