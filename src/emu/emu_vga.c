/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room headless VGA text mode + Bochs VBE (BGA) framebuffer (ADR-0324 M5b). */
#include "emu_vga.h"

#include <string.h>

#define EMU_VGA_RETRACE_PERIOD 50000u

static uint8_t vga_read_byte(EmuVga *vga, uint64_t offset) {
    uint16_t port = (uint16_t)(EMU_VGA_PORT_BASE + offset);
    uint8_t val = 0xFFu;

    switch (port) {
    case 0x3C0u:
        val = vga->attr_index;
        break;
    case 0x3C1u:
        val = vga->attr_regs[vga->attr_index & 0x1Fu];
        break;
    case 0x3C2u:
        val = 0x10u; /* Input Status Register 0: switch sense */
        break;
    case 0x3C4u:
        val = vga->seq_index;
        break;
    case 0x3C5u:
        val = vga->seq_regs[vga->seq_index & 0x07u];
        break;
    case 0x3C6u:
        val = vga->dac_mask;
        break;
    case 0x3C7u:
        val = 0x03u; /* DAC state: read mode */
        break;
    case 0x3C8u:
        val = vga->dac_write_index;
        break;
    case 0x3C9u: {
        size_t idx = (size_t)vga->dac_read_index * 3u + vga->dac_sub_index;
        val = vga->dac_palette[idx];
        vga->dac_sub_index++;
        if (vga->dac_sub_index >= 3u) {
            vga->dac_sub_index = 0u;
            vga->dac_read_index = (uint8_t)(vga->dac_read_index + 1u);
        }
        break;
    }
    case 0x3CCu:
        val = vga->misc_output;
        break;
    case 0x3CEu:
        val = vga->gc_index;
        break;
    case 0x3CFu:
        val = vga->gc_regs[vga->gc_index & 0x0Fu];
        break;
    case 0x3D4u:
    case 0x3B4u:
        val = vga->crtc_index;
        break;
    case 0x3D5u:
    case 0x3B5u:
        val = vga->crtc_regs[vga->crtc_index & 0x1Fu];
        break;
    case 0x3DAu:
    case 0x3BAu:
        /* Reading Input Status Register 1 resets the attribute flip-flop. */
        vga->attr_flip_flop = false;
        val = vga->in_retrace ? 0x09u : 0x00u; /* VRetrace (bit 3) | DispEnable (bit 0) */
        break;
    default:
        break;
    }
    return val;
}

static void vga_write_byte(EmuVga *vga, uint64_t offset, uint8_t value) {
    uint16_t port = (uint16_t)(EMU_VGA_PORT_BASE + offset);

    switch (port) {
    case 0x3C0u:
        if (!vga->attr_flip_flop) {
            vga->attr_index = (uint8_t)(value & 0x3Fu);
        } else {
            vga->attr_regs[vga->attr_index & 0x1Fu] = value;
        }
        vga->attr_flip_flop = !vga->attr_flip_flop;
        break;
    case 0x3C2u:
        vga->misc_output = value;
        break;
    case 0x3C4u:
        vga->seq_index = (uint8_t)(value & 0x07u);
        break;
    case 0x3C5u:
        vga->seq_regs[vga->seq_index & 0x07u] = value;
        break;
    case 0x3C6u:
        vga->dac_mask = value;
        break;
    case 0x3C7u:
        vga->dac_read_index = value;
        vga->dac_sub_index = 0u;
        break;
    case 0x3C8u:
        vga->dac_write_index = value;
        vga->dac_sub_index = 0u;
        break;
    case 0x3C9u: {
        size_t idx = (size_t)vga->dac_write_index * 3u + vga->dac_sub_index;
        vga->dac_palette[idx] = (uint8_t)(value & 0x3Fu);
        vga->dac_sub_index++;
        if (vga->dac_sub_index >= 3u) {
            vga->dac_sub_index = 0u;
            vga->dac_write_index = (uint8_t)(vga->dac_write_index + 1u);
        }
        break;
    }
    case 0x3CEu:
        vga->gc_index = (uint8_t)(value & 0x0Fu);
        break;
    case 0x3CFu:
        vga->gc_regs[vga->gc_index & 0x0Fu] = value;
        break;
    case 0x3D4u:
    case 0x3B4u:
        vga->crtc_index = (uint8_t)(value & 0x1Fu);
        break;
    case 0x3D5u:
    case 0x3B5u:
        vga->crtc_regs[vga->crtc_index & 0x1Fu] = value;
        break;
    default:
        break;
    }
}

static uint32_t vga_port_read(void *user, uint64_t offset, int width) {
    EmuVga *vga = (EmuVga *)user;
    uint32_t val = 0u;
    int i;

    for (i = 0; i < width && i < 4; i++) {
        val |= (uint32_t)vga_read_byte(vga, offset + (uint64_t)i) << (i * 8);
    }
    return val;
}

static void vga_port_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuVga *vga = (EmuVga *)user;
    int i;

    for (i = 0; i < width && i < 4; i++) {
        vga_write_byte(vga, offset + (uint64_t)i, (uint8_t)((value >> (i * 8)) & 0xFFu));
    }
}

static void vga_tick_fn(void *user, uint64_t cycles) {
    EmuVga *vga = (EmuVga *)user;

    vga->tick_accum += cycles;
    vga->in_retrace = ((vga->tick_accum / EMU_VGA_RETRACE_PERIOD) & 1u) != 0u;
}

static void vga_reset_fn(void *user) { emu_vga_reset((EmuVga *)user); }

static uint32_t vbe_port_read(void *user, uint64_t offset, int width) {
    EmuVga *vga = (EmuVga *)user;
    (void)width;

    if (offset == 0u) {
        return vga->vbe_index;
    }
    if (offset == 1u && vga->vbe_index < EMU_VBE_DISPI_REG_COUNT) {
        return vga->vbe_regs[vga->vbe_index];
    }
    return 0xFFFFu;
}

static void vbe_port_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuVga *vga = (EmuVga *)user;
    uint16_t v16 = (uint16_t)(value & 0xFFFFu);
    (void)width;

    if (offset == 0u) {
        vga->vbe_index = v16;
        return;
    }
    if (offset == 1u && vga->vbe_index < EMU_VBE_DISPI_REG_COUNT) {
        if (vga->vbe_index == EMU_VBE_DISPI_INDEX_ID) {
            return; /* ID is read-only */
        }
        vga->vbe_regs[vga->vbe_index] = v16;
        if (vga->vbe_index == EMU_VBE_DISPI_INDEX_XRES) {
            vga->vbe_regs[EMU_VBE_DISPI_INDEX_VIRT_WIDTH] = v16;
        }
        if (vga->vbe_index == EMU_VBE_DISPI_INDEX_YRES) {
            vga->vbe_regs[EMU_VBE_DISPI_INDEX_VIRT_HEIGHT] = v16;
        }
    }
}

static size_t vga_mmio_to_vram(const EmuVga *vga, uint64_t offset) {
    if (offset < 0x10000u) {
        uint64_t bank = (uint64_t)vga->vbe_regs[EMU_VBE_DISPI_INDEX_BANK];
        return (size_t)(bank * 0x10000u + offset);
    }
    return (size_t)offset;
}

static uint32_t vga_mmio_read(void *user, uint64_t offset, int width) {
    const EmuVga *vga = (const EmuVga *)user;
    uint32_t val = 0u;
    int i;

    if (!vga->vram) {
        return 0xFFFFFFFFu;
    }
    for (i = 0; i < width && i < 4; i++) {
        size_t pos = vga_mmio_to_vram(vga, offset + (uint64_t)i);
        uint8_t b = (pos < vga->vram_size) ? vga->vram[pos] : 0xFFu;
        val |= (uint32_t)b << (i * 8);
    }
    return val;
}

static void vga_mmio_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuVga *vga = (EmuVga *)user;
    int i;

    if (!vga->vram) {
        return;
    }
    for (i = 0; i < width && i < 4; i++) {
        size_t pos = vga_mmio_to_vram(vga, offset + (uint64_t)i);
        if (pos < vga->vram_size) {
            vga->vram[pos] = (uint8_t)((value >> (i * 8)) & 0xFFu);
        }
    }
}

static uint32_t vga_lfb_read(void *user, uint64_t offset, int width) {
    const EmuVga *vga = (const EmuVga *)user;
    uint32_t val = 0u;
    int i;

    if (!vga->vram) {
        return 0xFFFFFFFFu;
    }
    for (i = 0; i < width && i < 4; i++) {
        size_t pos = (size_t)(offset + (uint64_t)i);
        uint8_t b = (pos < vga->vram_size) ? vga->vram[pos] : 0xFFu;
        val |= (uint32_t)b << (i * 8);
    }
    return val;
}

static void vga_lfb_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuVga *vga = (EmuVga *)user;
    int i;

    if (!vga->vram) {
        return;
    }
    for (i = 0; i < width && i < 4; i++) {
        size_t pos = (size_t)(offset + (uint64_t)i);
        if (pos < vga->vram_size) {
            vga->vram[pos] = (uint8_t)((value >> (i * 8)) & 0xFFu);
        }
    }
}

const EmuDevOps emu_vga_port_ops = {vga_port_read, vga_port_write, vga_tick_fn, vga_reset_fn};
const EmuDevOps emu_vbe_port_ops = {vbe_port_read, vbe_port_write, NULL, NULL};
const EmuDevOps emu_vga_mmio_ops = {vga_mmio_read, vga_mmio_write, NULL, NULL};
const EmuDevOps emu_vga_lfb_ops = {vga_lfb_read, vga_lfb_write, NULL, NULL};

void emu_vga_init(EmuVga *vga, uint8_t *vram, size_t vram_size, uint64_t lfb_base) {
    memset(vga, 0, sizeof(*vga));
    vga->vram = vram;
    vga->vram_size = vram_size;
    vga->lfb_base = lfb_base;
    emu_vga_reset(vga);
}

void emu_vga_reset(EmuVga *vga) {
    uint8_t *vram = vga->vram;
    size_t vram_size = vga->vram_size;
    uint64_t lfb_base = vga->lfb_base;

    memset(vga, 0, sizeof(*vga));
    vga->vram = vram;
    vga->vram_size = vram_size;
    vga->lfb_base = lfb_base;
    vga->misc_output = 0x67u; /* color emulation (0x3D4/0x3DA), 25 MHz */
    vga->dac_mask = 0xFFu;
    vga->vbe_regs[EMU_VBE_DISPI_INDEX_ID] = EMU_VBE_DISPI_ID5;
    vga->vbe_regs[EMU_VBE_DISPI_INDEX_XRES] = 640u;
    vga->vbe_regs[EMU_VBE_DISPI_INDEX_YRES] = 480u;
    vga->vbe_regs[EMU_VBE_DISPI_INDEX_BPP] = 8u;
    vga->vbe_regs[EMU_VBE_DISPI_INDEX_VIRT_WIDTH] = 640u;
    vga->vbe_regs[EMU_VBE_DISPI_INDEX_VIRT_HEIGHT] = 480u;
}

bool emu_vga_register(EmuVga *vga, EmuBus *bus) {
    if (!emu_bus_register_device(bus, &emu_vga_port_ops, vga)) {
        return false;
    }
    if (!emu_bus_register_port(bus, EMU_VGA_PORT_BASE, EMU_VGA_PORT_SIZE, &emu_vga_port_ops, vga)) {
        return false;
    }
    if (!emu_bus_register_port(bus, EMU_VBE_INDEX_PORT, 2u, &emu_vbe_port_ops, vga)) {
        return false;
    }
    if (!emu_bus_register_mmio(bus, EMU_VGA_MMIO_BASE, EMU_VGA_MMIO_SIZE, &emu_vga_mmio_ops, vga)) {
        return false;
    }
    if (vga->lfb_base != 0u && vga->vram_size > 0u) {
        if (!emu_bus_register_mmio(bus, vga->lfb_base, (uint64_t)vga->vram_size, &emu_vga_lfb_ops,
                                   vga)) {
            return false;
        }
    }
    return true;
}

uint16_t emu_vga_text_cell(const EmuVga *vga, uint32_t col, uint32_t row) {
    size_t pos;

    if (!vga->vram || col >= EMU_VGA_TEXT_COLS || row >= EMU_VGA_TEXT_ROWS) {
        return 0u;
    }
    pos = EMU_VGA_TEXT_OFFSET + (size_t)(row * EMU_VGA_TEXT_COLS + col) * 2u;
    if (pos + 1u >= vga->vram_size) {
        return 0u;
    }
    return (uint16_t)((uint16_t)vga->vram[pos] | ((uint16_t)vga->vram[pos + 1u] << 8));
}

void emu_vga_fb_info(const EmuVga *vga, EmuVgaFbInfo *out) {
    uint16_t en = vga->vbe_regs[EMU_VBE_DISPI_INDEX_ENABLE];
    uint16_t bpp = vga->vbe_regs[EMU_VBE_DISPI_INDEX_BPP];
    uint16_t vwidth = vga->vbe_regs[EMU_VBE_DISPI_INDEX_VIRT_WIDTH];

    out->width = vga->vbe_regs[EMU_VBE_DISPI_INDEX_XRES];
    out->height = vga->vbe_regs[EMU_VBE_DISPI_INDEX_YRES];
    out->bpp = bpp;
    out->stride = (uint32_t)vwidth * ((uint32_t)(bpp + 7u) / 8u);
    out->enabled = (en & EMU_VBE_DISPI_ENABLED) != 0u;
    out->lfb_enabled = (en & EMU_VBE_DISPI_LFB_ENABLED) != 0u;
}
