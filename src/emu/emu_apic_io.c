/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "emu/emu_apic_io.h"

#include <string.h>

/* Indirect register read: IOREGSEL selects, IOWIN accesses. Only dword width
 * is meaningful for the I/O APIC register space; other widths return 0. */
uint32_t emu_apic_io_read(void *user, uint64_t offset, int width) {
    EmuApicIo *io = (EmuApicIo *)user;
    if (io == NULL || width != 4) {
        return 0;
    }
    const uint64_t off = offset & (EMU_APIC_IO_PAGE_SIZE - 1u);
    if (off == 0x00u) { /* IOREGSEL */
        return io->select;
    }
    if (off != 0x10u) { /* IOWIN only */
        return 0;
    }
    switch (io->select) {
    case EMU_APIC_IO_REG_ID:
        return io->id & 0xFF000000u;
    case EMU_APIC_IO_REG_VER:
        return EMU_APIC_IO_VERSION_REG;
    case EMU_APIC_IO_REG_ARB:
        return EMU_APIC_IO_ARB_REG;
    default:
        if (io->select >= 0x10u && io->select < 0x40u) {
            const uint32_t idx = (io->select - 0x10u);
            const uint32_t pin = idx / 2u;
            if (pin < EMU_APIC_IO_PIN_COUNT) {
                if ((idx % 2u) == 0u) {
                    return io->redtbl_low[pin];
                }
                return io->redtbl_high[pin] & 0xFF000000u;
            }
        }
        return 0;
    }
}

void emu_apic_io_write(void *user, uint64_t offset, int width, uint32_t value) {
    EmuApicIo *io = (EmuApicIo *)user;
    if (io == NULL || width != 4) {
        return;
    }
    const uint64_t off = offset & (EMU_APIC_IO_PAGE_SIZE - 1u);
    if (off == 0x00u) {
        io->select = value;
        return;
    }
    if (off != 0x10u) {
        return;
    }
    switch (io->select) {
    case EMU_APIC_IO_REG_ID:
        io->id = value & 0xFF000000u;
        return;
    default:
        if (io->select >= 0x10u && io->select < 0x40u) {
            const uint32_t idx = (io->select - 0x10u);
            const uint32_t pin = idx / 2u;
            if (pin < EMU_APIC_IO_PIN_COUNT) {
                if ((idx % 2u) == 0u) {
                    io->redtbl_low[pin] = value;
                } else {
                    io->redtbl_high[pin] = value & 0xFF000000u;
                }
            }
        }
        return;
    }
}

void emu_apic_io_raise_pin(EmuApicIo *io, int pin) {
    if (io == NULL || io->local == NULL || pin < 0 || (uint32_t)pin >= EMU_APIC_IO_PIN_COUNT) {
        return;
    }
    const uint32_t rte = io->redtbl_low[pin];
    if ((rte & EMU_APIC_IO_RTE_MASK) != 0u) {
        return;
    }
    /* Physical destination mode only: bits 63:56 hold the target APIC ID. */
    const uint32_t dest = io->redtbl_high[pin] >> 24;
    if (dest != io->local->id) {
        return;
    }
    const int vector = (int)(rte & EMU_APIC_IO_RTE_VECTOR);
    const bool level = (rte & EMU_APIC_IO_RTE_TRIGGER) != 0u;
    if (level) {
        if ((rte & EMU_APIC_IO_RTE_REMOTE_IRR) != 0u) {
            return; /* accepted but not fully serviced; re-arm needs a new edge */
        }
        io->redtbl_low[pin] = rte | EMU_APIC_IO_RTE_REMOTE_IRR;
    }
    emu_apic_local_raise(io->local, vector);
}

void emu_apic_io_lower_pin(EmuApicIo *io, int pin) {
    if (io == NULL || io->local == NULL || pin < 0 || (uint32_t)pin >= EMU_APIC_IO_PIN_COUNT) {
        return;
    }
    const uint32_t rte = io->redtbl_low[pin];
    if ((rte & EMU_APIC_IO_RTE_TRIGGER) == 0u) {
        return; /* edge-triggered inputs have no level to remove */
    }
    emu_apic_local_lower(io->local, (int)(rte & EMU_APIC_IO_RTE_VECTOR));
}

void emu_apic_io_attach_local(EmuApicIo *io, EmuApicLocal *local) {
    if (io == NULL) {
        return;
    }
    io->local = local;
}

static void apic_io_tick(void *user, uint64_t cycles) {
    (void)user;
    (void)cycles;
}

static void apic_io_reset(void *user) { emu_apic_io_reset((EmuApicIo *)user); }

const EmuDevOps emu_apic_io_ops = {emu_apic_io_read, emu_apic_io_write, apic_io_tick,
                                   apic_io_reset};

void emu_apic_io_reset(EmuApicIo *io) {
    /* Board-level wiring (the attached Local APIC) survives reset; only
     * device state is cleared. */
    EmuApicLocal *wiring = io->local;
    memset(io, 0, sizeof(*io));
    io->local = wiring;
    /* Reset masks all redirection entries (82093AA default). */
    for (uint32_t i = 0; i < EMU_APIC_IO_PIN_COUNT; i++) {
        io->redtbl_low[i] = EMU_APIC_IO_RTE_MASK;
    }
}

void emu_apic_io_init(EmuApicIo *io) { emu_apic_io_reset(io); }

bool emu_apic_io_register(EmuApicIo *io, EmuBus *bus, uint64_t base) {
    return emu_bus_register_mmio(bus, base, EMU_APIC_IO_PAGE_SIZE, &emu_apic_io_ops, io);
}
