/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Unit tests for the clean-room 82093AA-compatible I/O APIC device and its
 * redirection-table delivery into the Local APIC (TC-563 / ADR-0324 M5
 * optional). Expected values are derived by hand from Intel SDM Vol. 3
 * Ch. 12 and the 82093AA register map. Zero global state, zero malloc, zero
 * host wall-clock access. */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "emu/emu_apic_io.h"
#include "emu/emu_bus.h"
#include "exec.h"

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        g_checks++;                                                                                \
        if (!(cond)) {                                                                             \
            g_fails++;                                                                             \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                        \
        }                                                                                          \
    } while (0)

/* ---- helpers: indirect register access through the bus ---- */

#define IO_BASE 0xFEC00000ULL
#define IO_OFF_SEL 0x00u
#define IO_OFF_WIN 0x10u

static uint32_t io_win(EmuBus *bus, uint32_t index) {
    emu_bus_mmio_write(bus, IO_BASE + IO_OFF_SEL, 4, index);
    return emu_bus_mmio_read(bus, IO_BASE + IO_OFF_WIN, 4);
}

static void io_win_write(EmuBus *bus, uint32_t index, uint32_t v) {
    emu_bus_mmio_write(bus, IO_BASE + IO_OFF_SEL, 4, index);
    emu_bus_mmio_write(bus, IO_BASE + IO_OFF_WIN, 4, v);
}

/* ---- 1. register access: IOREGSEL round-trip, ID masking, read-only regs ---- */

static void test_register_access(void) {
    EmuBus bus;
    EmuApicIo io;
    uint8_t mem[0x10000];

    emu_bus_init(&bus);
    emu_apic_io_init(&io);
    CHECK(emu_apic_io_register(&io, &bus, IO_BASE));

    /* Reset defaults: ID 0, version register, arbitration id 0. */
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ID) == 0);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_VER) == EMU_APIC_IO_VERSION_REG);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ARB) == 0);

    /* ID write keeps only bits 24..27. */
    io_win_write(&bus, EMU_APIC_IO_REG_ID, 0x01234567u);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ID) == 0x01000000u);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_VER) == EMU_APIC_IO_VERSION_REG); /* read-only */
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ARB) == 0);                       /* read-only */

    /* IOREGSEL itself round-trips and non-window offsets are inert. */
    emu_bus_mmio_write(&bus, IO_BASE + IO_OFF_SEL, 4, 0x12345678u);
    CHECK(emu_bus_mmio_read(&bus, IO_BASE + IO_OFF_SEL, 4) == 0x12345678u);
    CHECK(emu_bus_mmio_read(&bus, IO_BASE + 0x20u, 4) == 0);
    emu_bus_mmio_write(&bus, IO_BASE + 0x20u, 4, 0xFFFFFFFFu);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ID) == 0x01000000u); /* unaffected */

    /* Non-dword widths are ignored. */
    CHECK(emu_bus_mmio_read(&bus, IO_BASE + IO_OFF_WIN, 2) == 0);
    emu_bus_mmio_write(&bus, IO_BASE + IO_OFF_WIN, 1, 0xFFu);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ID) == 0x01000000u);

    /* Reset restores defaults. */
    emu_apic_io_reset(&io);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_ID) == 0);
    for (uint32_t i = 0; i < EMU_APIC_IO_PIN_COUNT; i++) {
        CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_LOW(i)) == EMU_APIC_IO_RTE_MASK);
        CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(i)) == 0);
    }

    (void)mem;
}

/* ---- 2. REDTBL round-trip: full field encode/decode ---- */

static void test_redtbl_roundtrip(void) {
    EmuBus bus;
    EmuApicIo io;

    emu_bus_init(&bus);
    emu_apic_io_init(&io);
    emu_apic_io_register(&io, &bus, IO_BASE);

    /* Entry 3: vector 0x41, lowest-priority delivery, level trigger, active
     * low, dest id 1, unmasked. */
    const uint32_t low = 0x41u | (0x1u << 8) | EMU_APIC_IO_RTE_POLARITY | EMU_APIC_IO_RTE_TRIGGER;
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(3), low);
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(3), 0x01000000u);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_LOW(3)) == low);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(3)) == 0x01000000u);

    /* High dword keeps only the destination field (bits 63:56). */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(3), 0x00ABCDEFu);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(3)) == (0x00ABCDEFu & 0xFF000000u));

    /* Entries are independent. */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(23), 0x00000052u);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_LOW(23)) == 0x52u);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_LOW(3)) == low);

    /* Indices beyond 24 entries read 0. */
    CHECK(io_win(&bus, 0x40u) == 0);
    CHECK(io_win(&bus, 0xFFu) == 0);
}

/* ---- 3. delivery through the redirection table ---- */

static void test_delivery(void) {
    EmuBus bus;
    EmuApicIo io;
    EmuApicLocal apic;

    emu_bus_init(&bus);
    emu_apic_io_init(&io);
    emu_apic_io_register(&io, &bus, IO_BASE);
    emu_apic_local_init(&apic, 0x01);
    emu_apic_local_register(&apic, &bus, 0xFEE00000ULL);
    emu_apic_io_attach_local(&io, &apic);

    /* No local APIC attached: raise is inert. */
    emu_apic_io_attach_local(&io, NULL);
    emu_apic_io_raise_pin(&io, 0);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Entry 0: vector 0x41, physical dest id 1, edge, unmasked. */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(0), 0x41u);
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(0), 0x01000000u);

    /* Without an attachment nothing is delivered even with a valid RTE. */
    emu_apic_io_raise_pin(&io, 0);
    CHECK(emu_apic_local_ack(&apic) == -1);

    emu_apic_io_attach_local(&io, &apic);
    apic.svr |= 0x100u; /* enable the Local APIC (SVR bit 8) */

    /* Masked by default after re-init: raise drops. */
    emu_apic_io_reset(&io);
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(0), 0x41u | EMU_APIC_IO_RTE_MASK);
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(0), 0x01000000u);
    emu_apic_io_raise_pin(&io, 0);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Unmask: delivery lands in the Local APIC. */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(0), 0x41u);
    emu_apic_io_raise_pin(&io, 0);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_LOW(0)) == 0x41u); /* edge: no remote IRR */
    CHECK(emu_apic_local_ack(&apic) == 0x41);
    emu_bus_mmio_write(&bus, 0xFEE00000ULL + EMU_APIC_OFF_EOI, 4, 0); /* retire 0x41 */
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Destination mismatch drops. */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(0), 0x02000000u);
    emu_apic_io_raise_pin(&io, 0);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Matching destination delivers again. */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(0), 0x01000000u);
    emu_apic_io_raise_pin(&io, 0);
    CHECK(emu_apic_local_ack(&apic) == 0x41);
}

/* ---- 4. level-triggered semantics: remote IRR + lower ---- */

static void test_level_triggered(void) {
    EmuBus bus;
    EmuApicIo io;
    EmuApicLocal apic;

    emu_bus_init(&bus);
    emu_apic_io_init(&io);
    emu_apic_io_register(&io, &bus, IO_BASE);
    emu_apic_local_init(&apic, 0x01);
    apic.svr |= 0x100u; /* enable the Local APIC (SVR bit 8) */
    emu_apic_local_register(&apic, &bus, 0xFEE00000ULL);
    emu_apic_io_attach_local(&io, &apic);

    /* Entry 1: vector 0x42, level-triggered, dest id 1, unmasked. */
    const uint32_t low = 0x42u | EMU_APIC_IO_RTE_TRIGGER;
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(1), low);
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_HIGH(1), 0x01000000u);
    emu_apic_io_raise_pin(&io, 1);
    CHECK(io_win(&bus, EMU_APIC_IO_REG_REDTBL_LOW(1)) ==
          (low | EMU_APIC_IO_RTE_REMOTE_IRR)); /* remote IRR recorded */
    CHECK(emu_apic_local_ack(&apic) == 0x42);
    emu_bus_mmio_write(&bus, 0xFEE00000ULL + EMU_APIC_OFF_EOI, 4, 0); /* retire 0x42 */

    /* Re-assert with remote IRR still set is dropped (no EOI broadcast
     * modeled; re-arm requires a new edge after clear). */
    emu_apic_io_raise_pin(&io, 1);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Lower forwards a drop of the still-pending vector. */
    emu_apic_local_raise(&apic, 0x43);
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(2), 0x43u | EMU_APIC_IO_RTE_TRIGGER);
    emu_apic_io_lower_pin(&io, 2);
    CHECK(emu_apic_local_ack(&apic) == -1);

    /* Lower on an edge-triggered entry is inert. */
    io_win_write(&bus, EMU_APIC_IO_REG_REDTBL_LOW(3), 0x44u);
    emu_apic_local_raise(&apic, 0x44);
    emu_apic_io_lower_pin(&io, 3);
    CHECK(emu_apic_local_ack(&apic) == 0x44);

    /* Pin out of range: inert. */
    emu_apic_io_raise_pin(&io, EMU_APIC_IO_PIN_COUNT);
    emu_apic_io_raise_pin(&io, -1);
    CHECK(emu_apic_local_ack(&apic) == -1);
}

/* ---- 5. guest e2e: program REDTBL through IOWIN via MMIO routing ---- */

static void test_guest_e2e(void) {
    EmuBus bus;
    EmuApicIo io;
    EmuApicLocal apic;
    ExecCpu cpu;
    static uint8_t mem[0x10000];

    emu_bus_init(&bus);
    emu_apic_io_init(&io);
    emu_apic_io_register(&io, &bus, IO_BASE);
    emu_apic_local_init(&apic, 0x01);
    apic.svr |= 0x100u; /* enable the Local APIC (SVR bit 8) */
    emu_apic_io_attach_local(&io, &apic);

    /* mov dword [0xFEC00000], 0x10   (IOREGSEL <- REDTBL[0] low)
     * mov dword [0xFEC00010], 0x51   (IOWIN: vector 0x51, edge, unmasked)
     * mov dword [0xFEC00000], 0x11   (IOREGSEL <- REDTBL[0] high)
     * mov dword [0xFEC00010], 0x01000000 (dest id 1)
     * mov eax, [0xFEC00010]          (read back the selected high dword)
     * ret */
    static const uint8_t code[] = {
        0xC7, 0x05, 0x00, 0x00, 0xC0, 0xFE, 0x10, 0x00, 0x00, 0x00, 0xC7, 0x05,
        0x10, 0x00, 0xC0, 0xFE, 0x51, 0x00, 0x00, 0x00, 0xC7, 0x05, 0x00, 0x00,
        0xC0, 0xFE, 0x11, 0x00, 0x00, 0x00, 0xC7, 0x05, 0x10, 0x00, 0xC0, 0xFE,
        0x00, 0x00, 0x00, 0x01, 0x8B, 0x05, 0x10, 0x00, 0xC0, 0xFE, 0xC3,
    };

    exec_init_mem(&cpu, 32, 0x1000, mem, sizeof(mem));
    exec_load_image(&cpu, code, sizeof(code));
    emu_bus_attach_mmio(&cpu, &bus);

    ExecResult r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    r = exec_step(&cpu);
    CHECK(r == EXEC_OK);
    CHECK(exec_reg_get(&cpu, 0, 0) == 0x01000000u); /* REDTBL[0] high read-back */

    /* Programmed from guest code: pin 0 now delivers vector 0x51. */
    emu_apic_io_raise_pin(&io, 0);
    CHECK(emu_apic_local_ack(&apic) == 0x51);
}

int main(void) {
    test_register_access();
    test_redtbl_roundtrip();
    test_delivery();
    test_level_triggered();
    test_guest_e2e();

    printf("%d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
