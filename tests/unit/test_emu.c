/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "emu/emu_bus.h"
#include "emu/emu_pic8259.h"
#include "emu/emu_pit8254.h"
#include "emu/emu_ps2_8042.h"
#include "emu/emu_rtc146818.h"
#include "emu/emu_uart16550.h"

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

typedef struct TestIoDev {
    uint32_t regs[4];
    uint64_t ticks;
    uint32_t resets;
} TestIoDev;

static uint32_t test_dev_read(void *user, uint64_t offset, int width) {
    TestIoDev *d = (TestIoDev *)user;
    (void)width;
    if (offset < 4) {
        return d->regs[offset];
    }
    return 0xFFFFFFFFu;
}

static void test_dev_write(void *user, uint64_t offset, int width, uint32_t value) {
    TestIoDev *d = (TestIoDev *)user;
    (void)width;
    if (offset < 4) {
        d->regs[offset] = value;
    }
}

static void test_dev_tick(void *user, uint64_t cycles) {
    TestIoDev *d = (TestIoDev *)user;
    d->ticks += cycles;
}

static void test_dev_reset(void *user) {
    TestIoDev *d = (TestIoDev *)user;
    memset(d->regs, 0, sizeof(d->regs));
    d->resets++;
}

static const EmuDevOps k_test_dev_ops = {
    test_dev_read,
    test_dev_write,
    test_dev_tick,
    test_dev_reset,
};

static void test_emu_bus_port_and_mmio_dispatch(void) {
    EmuBus bus;
    TestIoDev dev;
    ExecCpu cpu;
    static uint8_t mem[EXEC_MEM_SIZE];
    /* OUT 0x80, AL ; IN AL, 0x81 ; HLT */
    static const uint8_t code[] = {0xE6, 0x80, 0xE4, 0x81, 0xF4};

    memset(&dev, 0, sizeof(dev));
    emu_bus_init(&bus);
    CHECK(emu_bus_register_device(&bus, &k_test_dev_ops, &dev));
    CHECK(emu_bus_register_port(&bus, 0x80, 4, &k_test_dev_ops, &dev));
    CHECK(emu_bus_register_mmio(&bus, 0xFEE00000ULL, 4, &k_test_dev_ops, &dev));

    /* Open-bus reads on unmapped addresses */
    CHECK(emu_bus_port_in(&bus, 0x99, 1) == 0xFFu);
    CHECK(emu_bus_port_in(&bus, 0x99, 2) == 0xFFFFu);
    CHECK(emu_bus_port_in(&bus, 0x99, 4) == 0xFFFFFFFFu);

    /* Width masking */
    emu_bus_port_out(&bus, 0x82, 1, 0x1234u);
    CHECK(emu_bus_port_in(&bus, 0x82, 1) == 0x34u);
    emu_bus_mmio_write(&bus, 0xFEE00001ULL, 2, 0x123456u);
    CHECK(emu_bus_mmio_read(&bus, 0xFEE00001ULL, 2) == 0x3456u);

    /* Tick and reset fan-out */
    emu_bus_tick(&bus, 25);
    CHECK(dev.ticks == 25);
    emu_bus_reset(&bus);
    CHECK(dev.resets == 1);
    CHECK(dev.regs[2] == 0);

    /* Attach to ExecCpu and drive IN/OUT instructions */
    dev.regs[1] = 0x5Au;
    memset(mem, 0, sizeof(mem));
    exec_init(&cpu, 16, 0x100, mem);
    exec_load_image(&cpu, code, sizeof(code));
    emu_bus_attach(&cpu, &bus);
    cpu.gpr[EXEC_AX] = 0xA5u;
    CHECK(exec_step(&cpu) == EXEC_OK);
    CHECK(dev.regs[0] == 0xA5u);
    CHECK(exec_step(&cpu) == EXEC_OK);
    CHECK((cpu.gpr[EXEC_AX] & 0xFFu) == 0x5Au);
}

static void test_emu_pic8259_icw_cascade_and_eoi(void) {
    EmuBus bus;
    EmuPic8259 pic;

    emu_bus_init(&bus);
    emu_pic8259_init(&pic);
    CHECK(emu_pic8259_register(&pic, &bus));

    /* Standard PC remap: master -> 0x20, slave -> 0x28 */
    emu_bus_port_out(&bus, 0x20, 1, 0x11u); /* ICW1: edge, cascade, ICW4 needed */
    emu_bus_port_out(&bus, 0xA0, 1, 0x11u);
    emu_bus_port_out(&bus, 0x21, 1, 0x20u); /* ICW2: master vector base 0x20 */
    emu_bus_port_out(&bus, 0xA1, 1, 0x28u); /* ICW2: slave vector base 0x28 */
    emu_bus_port_out(&bus, 0x21, 1, 0x04u); /* ICW3: slave on IRQ2 */
    emu_bus_port_out(&bus, 0xA1, 1, 0x02u); /* ICW3: cascade identity 2 */
    emu_bus_port_out(&bus, 0x21, 1, 0x01u); /* ICW4: 8086 mode */
    emu_bus_port_out(&bus, 0xA1, 1, 0x01u);

    /* Unmask all */
    emu_bus_port_out(&bus, 0x21, 1, 0x00u);
    emu_bus_port_out(&bus, 0xA1, 1, 0x00u);
    CHECK(!emu_pic8259_has_pending(&pic));

    /* Raise slave IRQ12 (slave pin 4 -> vector 0x2C) and master IRQ1 (0x21) */
    emu_pic8259_raise_irq(&pic, 12);
    CHECK(emu_pic8259_has_pending(&pic));
    emu_pic8259_raise_irq(&pic, 1);

    /* Master IRQ1 has higher priority than cascaded IRQ2 */
    CHECK(emu_pic8259_ack(&pic) == 0x21);
    /* OCW3: read ISR on master */
    emu_bus_port_out(&bus, 0x20, 1, 0x0Bu);
    CHECK(emu_bus_port_in(&bus, 0x20, 1) == 0x02u);

    /* IRQ1 in-service blocks lower priority IRQ2 until EOI */
    CHECK(emu_pic8259_ack(&pic) == -1);
    emu_bus_port_out(&bus, 0x20, 1, 0x20u); /* non-specific EOI */

    /* Now cascaded slave IRQ12 wins */
    CHECK(emu_pic8259_ack(&pic) == 0x2C);
    emu_bus_port_out(&bus, 0xA0, 1, 0x64u); /* specific EOI for slave pin 4 */
    emu_bus_port_out(&bus, 0x20, 1, 0x62u); /* specific EOI for master IRQ2 */
    emu_pic8259_lower_irq(&pic, 1);
    emu_pic8259_lower_irq(&pic, 12);
    CHECK(!emu_pic8259_has_pending(&pic));
}

typedef struct TestIrqLog {
    int count[16];
    bool level[16];
    uint8_t tx[64];
    size_t n_tx;
    bool a20;
    int a20_changes;
} TestIrqLog;

static void test_irq_cb(void *user, int irq, bool asserted) {
    TestIrqLog *log = (TestIrqLog *)user;
    if (irq >= 0 && irq < 16) {
        log->level[irq] = asserted;
        if (asserted) {
            log->count[irq]++;
        }
    }
}

static void test_tx_cb(void *user, uint8_t byte) {
    TestIrqLog *log = (TestIrqLog *)user;
    if (log->n_tx < sizeof(log->tx)) {
        log->tx[log->n_tx++] = byte;
    }
}

static void test_a20_cb(void *user, bool enabled) {
    TestIrqLog *log = (TestIrqLog *)user;
    log->a20 = enabled;
    log->a20_changes++;
}

static void test_emu_pit8254_modes_and_latch(void) {
    EmuBus bus;
    EmuPit8254 pit;
    TestIrqLog log;

    memset(&log, 0, sizeof(log));
    emu_bus_init(&bus);
    emu_pit8254_init(&pit, 1, test_irq_cb, &log);
    CHECK(emu_pit8254_register(&pit, &bus));

    /* Mode 2 (rate generator), lo/hi access, reload = 10 */
    emu_bus_port_out(&bus, 0x43, 1, 0x34u);
    emu_bus_port_out(&bus, 0x40, 1, 10u);
    emu_bus_port_out(&bus, 0x40, 1, 0u);

    emu_bus_tick(&bus, 4);
    /* Latch counter command for channel 0 */
    emu_bus_port_out(&bus, 0x43, 1, 0x00u);
    {
        uint32_t lo = emu_bus_port_in(&bus, 0x40, 1);
        uint32_t hi = emu_bus_port_in(&bus, 0x40, 1);
        CHECK((lo | (hi << 8)) == 6u);
    }

    emu_bus_tick(&bus, 6);
    CHECK(log.count[0] == 1);
    emu_bus_tick(&bus, 20);
    CHECK(log.count[0] == 3);

    /* Mode 0 (interrupt on terminal count), reload = 3 */
    log.count[0] = 0;
    emu_bus_port_out(&bus, 0x43, 1, 0x30u);
    emu_bus_port_out(&bus, 0x40, 1, 3u);
    emu_bus_port_out(&bus, 0x40, 1, 0u);
    CHECK(!pit.ch[0].output);
    emu_bus_tick(&bus, 3);
    CHECK(pit.ch[0].output);
    CHECK(log.count[0] == 1);
    /* Mode 0 stays high and does not fire again */
    emu_bus_tick(&bus, 5);
    CHECK(log.count[0] == 1);
}

static void test_emu_uart16550_tx_rx_dlab_and_loopback(void) {
    EmuBus bus;
    EmuUart16550 uart;
    TestIrqLog log;
    uint8_t b = 0;

    memset(&log, 0, sizeof(log));
    emu_bus_init(&bus);
    emu_uart16550_init(&uart, 0x3F8u, 4, test_tx_cb, &log, test_irq_cb, &log);
    CHECK(emu_uart16550_register(&uart, &bus));

    /* DLAB=1 -> program divisor 0x000C */
    emu_bus_port_out(&bus, 0x3F8u + 3, 1, 0x80u);
    emu_bus_port_out(&bus, 0x3F8u + 0, 1, 0x0Cu);
    emu_bus_port_out(&bus, 0x3F8u + 1, 1, 0x00u);
    CHECK(emu_bus_port_in(&bus, 0x3F8u + 0, 1) == 0x0Cu);
    CHECK(emu_bus_port_in(&bus, 0x3F8u + 1, 1) == 0x00u);
    emu_bus_port_out(&bus, 0x3F8u + 3, 1, 0x03u); /* 8N1, DLAB=0 */

    /* TX path */
    emu_bus_port_out(&bus, 0x3F8u, 1, 'O');
    emu_bus_port_out(&bus, 0x3F8u, 1, 'K');
    CHECK(log.n_tx == 2 && log.tx[0] == 'O' && log.tx[1] == 'K');
    CHECK(emu_uart16550_pop_tx(&uart, &b) && b == 'O');
    CHECK(emu_uart16550_pop_tx(&uart, &b) && b == 'K');
    CHECK(!emu_uart16550_pop_tx(&uart, &b));

    /* RX path + IRQ4 */
    emu_bus_port_out(&bus, 0x3F8u + 1, 1, 0x01u); /* enable RX data interrupt */
    CHECK(emu_uart16550_push_rx(&uart, 'A'));
    CHECK((emu_bus_port_in(&bus, 0x3F8u + 5, 1) & 0x01u) != 0);
    CHECK(log.level[4]);
    CHECK((emu_bus_port_in(&bus, 0x3F8u + 2, 1) & 0x0Fu) == 0x04u);
    CHECK(emu_bus_port_in(&bus, 0x3F8u, 1) == 'A');
    CHECK(!log.level[4]);

    /* MCR loopback */
    emu_bus_port_out(&bus, 0x3F8u + 4, 1, 0x10u);
    emu_bus_port_out(&bus, 0x3F8u, 1, 'Z');
    CHECK((emu_bus_port_in(&bus, 0x3F8u + 5, 1) & 0x01u) != 0);
    CHECK(emu_bus_port_in(&bus, 0x3F8u, 1) == 'Z');
}

static void test_emu_rtc146818_cmos_nmi_and_det_tick(void) {
    EmuBus bus;
    EmuRtc146818 rtc;

    emu_bus_init(&bus);
    emu_rtc146818_init(&rtc, 10, NULL, NULL);
    CHECK(emu_rtc146818_register(&rtc, &bus));

    /* NMI disable bit (bit 7 of 0x70) + CMOS NVRAM write/read */
    emu_bus_port_out(&bus, 0x70, 1, 0x80u | 0x20u);
    CHECK(rtc.nmi_disabled);
    emu_bus_port_out(&bus, 0x71, 1, 0x5Au);
    CHECK(emu_bus_port_in(&bus, 0x71, 1) == 0x5Au);

    /* BCD time rollover driven purely by deterministic ticks */
    emu_rtc146818_set_time(&rtc, 59, 59, 23, 31, 12, 26, 20, true);
    emu_bus_tick(&bus, 10); /* 1 second */
    emu_bus_port_out(&bus, 0x70, 1, 0x00u);
    CHECK(emu_bus_port_in(&bus, 0x71, 1) == 0x00u);
    emu_bus_port_out(&bus, 0x70, 1, 0x02u);
    CHECK(emu_bus_port_in(&bus, 0x71, 1) == 0x00u);
    emu_bus_port_out(&bus, 0x70, 1, 0x04u);
    CHECK(emu_bus_port_in(&bus, 0x71, 1) == 0x00u);
}

static void test_emu_ps2_8042_a20_and_scancode(void) {
    EmuBus bus;
    EmuPs28042 ps2;
    TestIrqLog log;

    memset(&log, 0, sizeof(log));
    emu_bus_init(&bus);
    emu_ps2_8042_init(&ps2, test_a20_cb, &log, test_irq_cb, &log);
    CHECK(emu_ps2_8042_register(&ps2, &bus, true));

    /* Self-test command 0xAA -> 0x55 */
    emu_bus_port_out(&bus, 0x64, 1, 0xAAu);
    CHECK((emu_bus_port_in(&bus, 0x64, 1) & 0x01u) != 0);
    CHECK(emu_bus_port_in(&bus, 0x60, 1) == 0x55u);

    /* Output port 0xD1 toggles A20 */
    emu_bus_port_out(&bus, 0x64, 1, 0xD1u);
    emu_bus_port_out(&bus, 0x60, 1, 0x03u); /* bit 1 = A20 enable */
    CHECK(ps2.a20_enabled);
    CHECK(log.a20);

    /* Fast A20 port 0x92 disables A20 */
    emu_bus_port_out(&bus, 0x92, 1, 0x00u);
    CHECK(!ps2.a20_enabled);
    CHECK(!log.a20);

    /* Scancode queue raises IRQ1 and clears when read */
    CHECK(emu_ps2_8042_push_key(&ps2, 0x1Eu));
    CHECK(log.level[1]);
    CHECK(emu_bus_port_in(&bus, 0x60, 1) == 0x1Eu);
    CHECK(!log.level[1]);
}

int main(void) {
    test_emu_bus_port_and_mmio_dispatch();
    test_emu_pic8259_icw_cascade_and_eoi();
    test_emu_pit8254_modes_and_latch();
    test_emu_uart16550_tx_rx_dlab_and_loopback();
    test_emu_rtc146818_cmos_nmi_and_det_tick();
    test_emu_ps2_8042_a20_and_scancode();

    if (g_fails != 0) {
        fprintf(stderr, "test_emu: %d of %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("test_emu: %d checks passed\n", g_checks);
    return 0;
}
