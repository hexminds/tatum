/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "emu/emu_bus.h"
#include "emu/emu_ide.h"
#include "emu/emu_pci.h"
#include "emu/emu_vga.h"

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

typedef struct TestIrqRec {
    int last_irq;
    bool asserted;
    int assert_count;
} TestIrqRec;

static void test_irq_cb(void *user, int irq, bool asserted) {
    TestIrqRec *r = (TestIrqRec *)user;
    r->last_irq = irq;
    r->asserted = asserted;
    if (asserted) {
        r->assert_count++;
    }
}

typedef struct TestDiskCb {
    uint8_t data[4u * EMU_IDE_SECTOR_SIZE];
    uint64_t total_sectors;
    int reads;
    int writes;
} TestDiskCb;

static bool test_disk_read(void *user, uint64_t lba, uint8_t *out_512) {
    TestDiskCb *d = (TestDiskCb *)user;
    if (lba >= d->total_sectors) {
        return false;
    }
    memcpy(out_512, d->data + lba * EMU_IDE_SECTOR_SIZE, EMU_IDE_SECTOR_SIZE);
    d->reads++;
    return true;
}

static bool test_disk_write(void *user, uint64_t lba, const uint8_t *in_512) {
    TestDiskCb *d = (TestDiskCb *)user;
    if (lba >= d->total_sectors) {
        return false;
    }
    memcpy(d->data + lba * EMU_IDE_SECTOR_SIZE, in_512, EMU_IDE_SECTOR_SIZE);
    d->writes++;
    return true;
}

static void test_vga_text_and_vbe_lfb(void) {
    static uint8_t vram[256u * 1024u];
    EmuBus bus;
    EmuVga vga;
    EmuVgaFbInfo info;

    memset(vram, 0, sizeof(vram));
    emu_bus_init(&bus);
    emu_vga_init(&vga, vram, sizeof(vram), EMU_VGA_LFB_DEFAULT_BASE);
    CHECK(emu_vga_register(&vga, &bus));

    /* Legacy VGA sequencer and CRTC index/data */
    emu_bus_port_out(&bus, 0x3C4u, 1, 0x02u);
    emu_bus_port_out(&bus, 0x3C5u, 1, 0x0Fu);
    CHECK(emu_bus_port_in(&bus, 0x3C5u, 1) == 0x0Fu);

    emu_bus_port_out(&bus, 0x3D4u, 1, 0x0Eu);
    emu_bus_port_out(&bus, 0x3D5u, 1, 0x12u);
    CHECK(emu_bus_port_in(&bus, 0x3D5u, 1) == 0x12u);

    /* Attribute flip-flop reset via 0x3DA */
    (void)emu_bus_port_in(&bus, 0x3DAu, 1);
    emu_bus_port_out(&bus, 0x3C0u, 1, 0x10u); /* index */
    emu_bus_port_out(&bus, 0x3C0u, 1, 0x0Cu); /* data */
    CHECK(emu_bus_port_in(&bus, 0x3C1u, 1) == 0x0Cu);

    /* Deterministic retrace toggle via tick */
    bool r0 = (emu_bus_port_in(&bus, 0x3DAu, 1) & 0x08u) != 0u;
    emu_bus_tick(&bus, 100000u);
    bool r1 = (emu_bus_port_in(&bus, 0x3DAu, 1) & 0x08u) != 0u;
    CHECK(r0 != r1 || vga.tick_accum == 100000u);

    /* Text-mode cell write at 0xB8000 */
    emu_bus_mmio_write(&bus, 0xB8000u, 2, 0x1F41u); /* 'A' bright white on blue */
    CHECK(emu_vga_text_cell(&vga, 0u, 0u) == 0x1F41u);

    /* DAC palette RGB6 */
    emu_bus_port_out(&bus, 0x3C8u, 1, 5u);
    emu_bus_port_out(&bus, 0x3C9u, 1, 0x11u);
    emu_bus_port_out(&bus, 0x3C9u, 1, 0x22u);
    emu_bus_port_out(&bus, 0x3C9u, 1, 0x33u);
    emu_bus_port_out(&bus, 0x3C7u, 1, 5u);
    CHECK(emu_bus_port_in(&bus, 0x3C9u, 1) == 0x11u);
    CHECK(emu_bus_port_in(&bus, 0x3C9u, 1) == 0x22u);
    CHECK(emu_bus_port_in(&bus, 0x3C9u, 1) == 0x33u);

    /* Bochs VBE dispi ID and mode programming */
    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_ID);
    CHECK(emu_bus_port_in(&bus, EMU_VBE_DATA_PORT, 2) == EMU_VBE_DISPI_ID5);

    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_ENABLE);
    emu_bus_port_out(&bus, EMU_VBE_DATA_PORT, 2, EMU_VBE_DISPI_DISABLED);
    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_XRES);
    emu_bus_port_out(&bus, EMU_VBE_DATA_PORT, 2, 320u);
    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_YRES);
    emu_bus_port_out(&bus, EMU_VBE_DATA_PORT, 2, 200u);
    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_BPP);
    emu_bus_port_out(&bus, EMU_VBE_DATA_PORT, 2, 32u);
    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_ENABLE);
    emu_bus_port_out(&bus, EMU_VBE_DATA_PORT, 2, EMU_VBE_DISPI_ENABLED | EMU_VBE_DISPI_LFB_ENABLED);

    emu_vga_fb_info(&vga, &info);
    CHECK(info.width == 320u && info.height == 200u && info.bpp == 32u);
    CHECK(info.stride == 320u * 4u);
    CHECK(info.enabled && info.lfb_enabled);

    /* Banked 0xA0000 write */
    emu_bus_port_out(&bus, EMU_VBE_INDEX_PORT, 2, EMU_VBE_DISPI_INDEX_BANK);
    emu_bus_port_out(&bus, EMU_VBE_DATA_PORT, 2, 1u);
    emu_bus_mmio_write(&bus, 0xA0000u, 1, 0x5Au);
    CHECK(vram[0x10000u] == 0x5Au);

    /* LFB MMIO write */
    emu_bus_mmio_write(&bus, EMU_VGA_LFB_DEFAULT_BASE + 16u, 4, 0x11223344u);
    CHECK(emu_bus_mmio_read(&bus, EMU_VGA_LFB_DEFAULT_BASE + 16u, 4) == 0x11223344u);
    CHECK(vram[16u] == 0x44u && vram[19u] == 0x11u);
}

static uint32_t pci_addr(uint8_t bus, uint8_t dev, uint8_t func, uint8_t offset) {
    return 0x80000000u | ((uint32_t)bus << 16) | ((uint32_t)(dev & 0x1Fu) << 11) |
           ((uint32_t)(func & 0x07u) << 8) | (uint32_t)(offset & 0xFCu);
}

static void test_pci_config_and_bar_probe(void) {
    EmuBus bus;
    EmuPciBus pci;
    EmuPciDevice *vga_dev;

    emu_bus_init(&bus);
    emu_pci_init(&pci);
    CHECK(emu_pci_register(&pci, &bus));

    vga_dev = emu_pci_add_device(&pci, 0u, 2u, 0u, 0x1234u, 0x1111u, 0x03u, 0x00u, 0x00u, 0x00u);
    CHECK(vga_dev != NULL);
    CHECK(emu_pci_set_bar(vga_dev, 0u, EMU_VGA_LFB_DEFAULT_BASE, 0x01000000u, false, 0x08u));

    /* Disabled CONFIG_ADDRESS (bit 31 = 0) returns all-1s */
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_ADDR_PORT, 4, 0x00001000u);
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 4) == 0xFFFFFFFFu);

    /* Absent device returns all-1s */
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_ADDR_PORT, 4, pci_addr(0u, 5u, 0u, 0x00u));
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 4) == 0xFFFFFFFFu);

    /* Present device vendor/device ID (dword and word) */
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_ADDR_PORT, 4, pci_addr(0u, 2u, 0u, 0x00u));
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 4) == 0x11111234u);
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 2) == 0x1234u);
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT + 2u, 2) == 0x1111u);

    /* Class code / subclass bytes */
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_ADDR_PORT, 4, pci_addr(0u, 2u, 0u, 0x08u));
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT + 3u, 1) == 0x03u);

    /* BAR0 size-mask probing: write 0xFFFFFFFF -> read ~(size-1)|type -> restore base */
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_ADDR_PORT, 4, pci_addr(0u, 2u, 0u, 0x10u));
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 4) == (EMU_VGA_LFB_DEFAULT_BASE | 0x08u));
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_DATA_PORT, 4, 0xFFFFFFFFu);
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 4) == 0xFF000008u);
    emu_bus_port_out(&bus, EMU_PCI_CONFIG_DATA_PORT, 4, 0xD0000000u);
    CHECK(emu_bus_port_in(&bus, EMU_PCI_CONFIG_DATA_PORT, 4) == 0xD0000008u);
}

static void test_ide_identify_and_pio_rw(void) {
    static uint8_t img[8u * EMU_IDE_SECTOR_SIZE];
    TestDiskCb cb_disk;
    TestIrqRec irq;
    EmuBus bus;
    EmuIde ide;
    EmuIdeSectorOps ops;
    uint16_t id[256];
    uint16_t sec[256];
    uint32_t i;

    memset(img, 0, sizeof(img));
    memset(&cb_disk, 0, sizeof(cb_disk));
    memset(&irq, 0, sizeof(irq));
    cb_disk.total_sectors = 4u;
    ops.read_sector = test_disk_read;
    ops.write_sector = test_disk_write;
    ops.user = &cb_disk;

    emu_bus_init(&bus);
    emu_ide_init(&ide, EMU_IDE_PRIMARY_CMD_BASE, EMU_IDE_PRIMARY_CTRL_BASE, EMU_IDE_PRIMARY_IRQ,
                 test_irq_cb, &irq);
    emu_ide_attach_memory(&ide, 0u, img, sizeof(img), "TATUM DISK 0", "SER0001");
    emu_ide_attach_callbacks(&ide, 1u, 4u, &ops, "TATUM DISK 1", "SER0002");
    CHECK(emu_ide_register(&ide, &bus));

    /* IDENTIFY master (slot 0) */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 6u, 1, 0xE0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0xECu);
    CHECK((emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CTRL_BASE, 1) & EMU_IDE_SR_DRQ) != 0u);
    CHECK(irq.assert_count == 1 && irq.last_irq == EMU_IDE_PRIMARY_IRQ);
    for (i = 0; i < 256u; i++) {
        id[i] = (uint16_t)emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE, 2);
    }
    CHECK((id[60] | ((uint32_t)id[61] << 16)) == 8u);
    CHECK((emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1) & EMU_IDE_SR_DRQ) == 0u);

    /* LBA28 WRITE SECTORS (0x30) to master LBA 2 via 16-bit PIO */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 1u); /* count = 1 */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 2u); /* LBA low */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 4u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 5u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 6u, 1, 0xE0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0x30u);
    for (i = 0; i < 256u; i++) {
        emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE, 2, 0xA000u + i);
    }
    CHECK(img[2u * EMU_IDE_SECTOR_SIZE] == 0x00u && img[2u * EMU_IDE_SECTOR_SIZE + 1u] == 0xA0u);

    /* LBA28 READ SECTORS (0x20) back via 32-bit PIO */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 1u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 2u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 4u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 5u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 6u, 1, 0xE0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0x20u);
    for (i = 0; i < 128u; i++) {
        uint32_t d = emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE, 4);
        sec[i * 2u] = (uint16_t)(d & 0xFFFFu);
        sec[i * 2u + 1u] = (uint16_t)(d >> 16);
    }
    CHECK(sec[0] == 0xA000u && sec[255] == 0xA0FFu);

    /* LBA48 WRITE EXT (0x34) + READ EXT (0x24) on slave (callback backend) LBA 3 */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 6u, 1, 0x50u); /* slave + LBA */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 0u);    /* count high */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 1u);    /* count low */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 0u);    /* LBA3 */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 3u);    /* LBA0 */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 4u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 4u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 5u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 5u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0x34u);
    for (i = 0; i < 256u; i++) {
        emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE, 2, 0x5500u + i);
    }
    CHECK(cb_disk.writes == 1);

    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 1u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 3u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 4u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 4u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 5u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 5u, 1, 0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0x24u);
    CHECK(cb_disk.reads == 1);
    CHECK(emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE, 2) == 0x5500u);

    /* Out-of-range LBA triggers ERR + ABRT */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 2u, 1, 1u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 3u, 1, 99u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 6u, 1, 0xF0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0x20u);
    CHECK((emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1) & EMU_IDE_SR_ERR) != 0u);
    CHECK((emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE + 1u, 1) & EMU_IDE_ER_ABRT) != 0u);

    /* nIEN suppresses IRQ */
    int before = irq.assert_count;
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CTRL_BASE, 1, EMU_IDE_CTRL_NIEN);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 6u, 1, 0xE0u);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1, 0xECu);
    CHECK(irq.assert_count == before);

    /* SRST clears DRQ and restores DRDY|DSC */
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CTRL_BASE, 1, EMU_IDE_CTRL_SRST);
    emu_bus_port_out(&bus, EMU_IDE_PRIMARY_CTRL_BASE, 1, 0u);
    CHECK((emu_bus_port_in(&bus, EMU_IDE_PRIMARY_CMD_BASE + 7u, 1) &
           (EMU_IDE_SR_DRQ | EMU_IDE_SR_DRDY)) == EMU_IDE_SR_DRDY);
}

static void test_m5b_bus_integration(void) {
    static uint8_t vram[64u * 1024u];
    static uint8_t disk[2u * EMU_IDE_SECTOR_SIZE];
    static uint8_t ram[EXEC_MEM_SIZE];
    /* 32-bit code:
     *   mov dx, 0xCF8
     *   mov eax, 0x80000000
     *   out dx, eax
     *   mov dx, 0xCFC
     *   in  eax, dx
     *   mov dx, 0x1F6
     *   mov al, 0xE0
     *   out dx, al
     *   mov dx, 0x1F7
     *   mov al, 0xEC
     *   out dx, al
     *   mov dx, 0x1F7
     *   in  al, dx
     *   hlt
     */
    const uint8_t code[] = {
        0x66, 0xBA, 0xF8, 0x0C,             /* mov dx, 0x0CF8 */
        0xB8, 0x00, 0x00, 0x00, 0x80,       /* mov eax, 0x80000000 */
        0xEF,                               /* out dx, eax */
        0x66, 0xBA, 0xFC, 0x0C,             /* mov dx, 0x0CFC */
        0xED,                               /* in eax, dx */
        0x66, 0xBA, 0xF6, 0x01,             /* mov dx, 0x01F6 */
        0xB0, 0xE0,                         /* mov al, 0xE0 */
        0xEE,                               /* out dx, al */
        0x66, 0xBA, 0xF7, 0x01,             /* mov dx, 0x01F7 */
        0xB0, 0xEC,                         /* mov al, 0xEC */
        0xEE,                               /* out dx, al */
        0x66, 0xBA, 0xF7, 0x01,             /* mov dx, 0x01F7 */
        0xEC,                               /* in al, dx */
        0xF4,                               /* hlt */
    };
    EmuBus bus;
    EmuVga vga;
    EmuPciBus pci;
    EmuIde ide;
    ExecCpu cpu;

    memset(vram, 0, sizeof(vram));
    memset(disk, 0, sizeof(disk));
    memset(ram, 0, sizeof(ram));

    emu_bus_init(&bus);
    emu_vga_init(&vga, vram, sizeof(vram), EMU_VGA_LFB_DEFAULT_BASE);
    emu_pci_init(&pci);
    emu_ide_init(&ide, EMU_IDE_PRIMARY_CMD_BASE, EMU_IDE_PRIMARY_CTRL_BASE, EMU_IDE_PRIMARY_IRQ,
                 NULL, NULL);
    (void)emu_pci_add_device(&pci, 0u, 0u, 0u, 0x8086u, 0x1237u, 0x06u, 0x00u, 0x00u, 0x00u);
    emu_ide_attach_memory(&ide, 0u, disk, sizeof(disk), "BUS DISK", "BUS001");

    CHECK(emu_vga_register(&vga, &bus));
    CHECK(emu_pci_register(&pci, &bus));
    CHECK(emu_ide_register(&ide, &bus));

    exec_init(&cpu, 32, 0x100u, ram);
    exec_load_image(&cpu, code, sizeof(code));
    emu_bus_attach(&cpu, &bus);

    ExecResult rc = EXEC_OK;
    for (int step = 0; step < 32 && rc == EXEC_OK; step++) {
        rc = exec_step(&cpu);
    }
    CHECK(rc == EXEC_ERR_HALTED);
    CHECK((cpu.gpr[EXEC_AX] & 0xFFFFFF00u) == 0x12378000u);
    CHECK((cpu.gpr[EXEC_AX] & 0xFFu) == (EMU_IDE_SR_DRDY | EMU_IDE_SR_DSC | EMU_IDE_SR_DRQ));
}

int main(void) {
    test_vga_text_and_vbe_lfb();
    test_pci_config_and_bar_probe();
    test_ide_identify_and_pio_rw();
    test_m5b_bus_integration();
    printf("test_emu_m5b: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails == 0 ? 0 : 1;
}
