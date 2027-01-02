/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Clean-room Intel 82093AA-compatible I/O APIC (ADR-0324 M5 optional / TC-563).
 *
 * Register set and semantics follow Intel SDM Vol. 3 Ch. 12 and the 82093AA
 * register map (manual derivation, no code copied from any emulator):
 * indirect access through a caller-mapped 4 KiB MMIO page (default base
 * 0xFEC00000) — IOREGSEL at offset 0x00 selects the dword register, IOWIN at
 * offset 0x10 reads/writes it. Deterministic: pure state transitions, no wall
 * clock (INV-05/INV-08). Delivery follows the M5a device convention: requests
 * arriving on input pins are translated through the (unmasked, matching-
 * destination) redirection entry and forwarded to the attached Local APIC via
 * emu_apic_local_raise/lower(); this device never touches ExecCpu.
 *
 * Documented non-goals (single-core deterministic model):
 * - message-based EOI broadcast from the Local APIC back to this device
 *   (level-triggered re-arm loop): Remote IRR is recorded as status and a
 *   re-assert requires a new pin edge;
 * - logical destination mode (LDR/DFR matching): physical ID matching only;
 * - x2APIC mode / MSI (rejected in TC-562 as scope creep). */
#ifndef TATUM_EMU_APIC_IO_H
#define TATUM_EMU_APIC_IO_H

#include <stdbool.h>
#include <stdint.h>

#include "emu_apic_local.h"
#include "emu_bus.h"

#define EMU_APIC_IO_PAGE_SIZE 0x1000u
#define EMU_APIC_IO_VERSION_REG 0x00170011u /* version 0x11, 24 entries */
#define EMU_APIC_IO_ARB_REG 0x00000000u     /* arbitration id 0 (single agent) */
#define EMU_APIC_IO_PIN_COUNT 24u

/* Indirect register indices. */
#define EMU_APIC_IO_REG_ID 0x00u
#define EMU_APIC_IO_REG_VER 0x01u
#define EMU_APIC_IO_REG_ARB 0x02u
#define EMU_APIC_IO_REG_REDTBL_LOW(n) (0x10u + 2u * (n))
#define EMU_APIC_IO_REG_REDTBL_HIGH(n) (0x11u + 2u * (n))

/* RTE field masks (low dword). */
#define EMU_APIC_IO_RTE_VECTOR 0x000000FFu
#define EMU_APIC_IO_RTE_DELIVERY 0x00000700u
#define EMU_APIC_IO_RTE_DEST_MODE 0x00000800u
#define EMU_APIC_IO_RTE_DELIV_STATUS 0x00001000u
#define EMU_APIC_IO_RTE_POLARITY 0x00002000u
#define EMU_APIC_IO_RTE_REMOTE_IRR 0x00004000u
#define EMU_APIC_IO_RTE_TRIGGER 0x00008000u
#define EMU_APIC_IO_RTE_MASK 0x00010000u

typedef struct EmuApicIo {
    uint32_t select; /* IOREGSEL */
    uint32_t id;     /* bits 24..27 */
    uint32_t redtbl_low[EMU_APIC_IO_PIN_COUNT];
    uint32_t redtbl_high[EMU_APIC_IO_PIN_COUNT]; /* bits 63:56 = dest ID */
    EmuApicLocal *local;                         /* attached Local APIC; NULL raises nothing */
} EmuApicIo;

extern const EmuDevOps emu_apic_io_ops;

void emu_apic_io_init(EmuApicIo *io);
void emu_apic_io_reset(EmuApicIo *io);
bool emu_apic_io_register(EmuApicIo *io, EmuBus *bus, uint64_t base);
void emu_apic_io_attach_local(EmuApicIo *io, EmuApicLocal *local);

/* Assert/deassert input pin (0..23): translate through the redirection entry
 * and forward to the attached Local APIC. Masked entries and destination-ID
 * mismatches drop the request. */
void emu_apic_io_raise_pin(EmuApicIo *io, int pin);
void emu_apic_io_lower_pin(EmuApicIo *io, int pin);

/* Internal EmuDevOps callbacks (also usable directly in tests). */
uint32_t emu_apic_io_read(void *user, uint64_t offset, int width);
void emu_apic_io_write(void *user, uint64_t offset, int width, uint32_t value);

#endif /* TATUM_EMU_APIC_IO_H */
