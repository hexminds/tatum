/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room headless VGA text mode + Bochs VBE (BGA) framebuffer (ADR-0324 M5b).
 *
 * Caller supplies VRAM storage; zero heap allocation, zero global mutable state,
 * zero GUI, and deterministic tick-driven retrace status (INV-05, INV-08). */
#ifndef TATUM_EMU_VGA_H
#define TATUM_EMU_VGA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "emu_bus.h"

#define EMU_VGA_PORT_BASE 0x3C0u
#define EMU_VGA_PORT_SIZE 0x20u
#define EMU_VBE_INDEX_PORT 0x01CEu
#define EMU_VBE_DATA_PORT 0x01CFu
#define EMU_VGA_MMIO_BASE 0xA0000u
#define EMU_VGA_MMIO_SIZE 0x20000u
#define EMU_VGA_LFB_DEFAULT_BASE 0xE0000000u
#define EMU_VGA_TEXT_OFFSET 0x18000u /* 0xB8000 - 0xA0000 */
#define EMU_VGA_TEXT_COLS 80u
#define EMU_VGA_TEXT_ROWS 25u

/* Bochs VBE / BGA dispi register indices */
#define EMU_VBE_DISPI_INDEX_ID 0u
#define EMU_VBE_DISPI_INDEX_XRES 1u
#define EMU_VBE_DISPI_INDEX_YRES 2u
#define EMU_VBE_DISPI_INDEX_BPP 3u
#define EMU_VBE_DISPI_INDEX_ENABLE 4u
#define EMU_VBE_DISPI_INDEX_BANK 5u
#define EMU_VBE_DISPI_INDEX_VIRT_WIDTH 6u
#define EMU_VBE_DISPI_INDEX_VIRT_HEIGHT 7u
#define EMU_VBE_DISPI_INDEX_X_OFFSET 8u
#define EMU_VBE_DISPI_INDEX_Y_OFFSET 9u
#define EMU_VBE_DISPI_REG_COUNT 10u

#define EMU_VBE_DISPI_ID5 0xB0C5u
#define EMU_VBE_DISPI_DISABLED 0x0000u
#define EMU_VBE_DISPI_ENABLED 0x0001u
#define EMU_VBE_DISPI_LFB_ENABLED 0x0040u

typedef struct EmuVgaFbInfo {
    uint16_t width;
    uint16_t height;
    uint16_t bpp;
    uint32_t stride;
    bool enabled;
    bool lfb_enabled;
} EmuVgaFbInfo;

typedef struct EmuVga {
    uint8_t *vram;
    size_t vram_size;
    uint64_t lfb_base;

    /* Legacy VGA register banks */
    uint8_t misc_output;
    uint8_t seq_index;
    uint8_t seq_regs[8];
    uint8_t crtc_index;
    uint8_t crtc_regs[32];
    uint8_t gc_index;
    uint8_t gc_regs[16];
    uint8_t attr_index;
    uint8_t attr_regs[32];
    bool attr_flip_flop;

    /* 256-entry RGB6 DAC palette */
    uint8_t dac_write_index;
    uint8_t dac_read_index;
    uint8_t dac_sub_index;
    uint8_t dac_palette[256u * 3u];
    uint8_t dac_mask;

    /* Deterministic vertical retrace state (Input Status Register 1, 0x3DA) */
    uint64_t tick_accum;
    bool in_retrace;

    /* Bochs VBE/BGA dispi state */
    uint16_t vbe_index;
    uint16_t vbe_regs[EMU_VBE_DISPI_REG_COUNT];
} EmuVga;

extern const EmuDevOps emu_vga_port_ops;
extern const EmuDevOps emu_vbe_port_ops;
extern const EmuDevOps emu_vga_mmio_ops;
extern const EmuDevOps emu_vga_lfb_ops;

void emu_vga_init(EmuVga *vga, uint8_t *vram, size_t vram_size, uint64_t lfb_base);
void emu_vga_reset(EmuVga *vga);
bool emu_vga_register(EmuVga *vga, EmuBus *bus);

/* Read-only headless inspection helpers */
uint16_t emu_vga_text_cell(const EmuVga *vga, uint32_t col, uint32_t row);
void emu_vga_fb_info(const EmuVga *vga, EmuVgaFbInfo *out);

#endif /* TATUM_EMU_VGA_H */
