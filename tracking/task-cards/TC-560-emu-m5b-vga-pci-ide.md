---
card_id: TC-560
title: "System-mode M5b: headless VGA/Bochs VBE framebuffer, PCI Type-1 config space, and IDE/ATA PIO"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-03
owner: funnyddq
whitelist:
  - src/CMakeLists.txt
  - src/emu/emu_vga.h
  - src/emu/emu_vga.c
  - src/emu/emu_pci.h
  - src/emu/emu_pci.c
  - src/emu/emu_ide.h
  - src/emu/emu_ide.c
  - tests/unit/CMakeLists.txt
  - tests/unit/test_emu_m5b.c
  - tests/test-cases.cmake
  - docs/test-cases.md
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - tracking/task-cards/TC-560-emu-m5b-vga-pci-ide.md
---

# TC-560 — System-Mode M5b: Headless VGA/Bochs VBE, PCI Config Space, and IDE/ATA PIO

- **Goal**: Implement the second slice of `ADR-0324` M5 inside the isolated, zero-global-state, pure-C11 `tatum_emu` static library (`src/emu/`):
  1. **VGA text mode + Bochs VBE (BGA) headless framebuffer** (`src/emu/emu_vga.{h,c}`): legacy VGA register subset (`0x3C0–0x3DF`), Bochs VBE dispi ports (`0x01CE`/`0x01CF`, ID `0xB0C5`), text/LFB MMIO over a caller-supplied VRAM buffer (zero `malloc`, no GUI).
  2. **PCI Type-1 configuration space** (`src/emu/emu_pci.{h,c}`): `CONFIG_ADDRESS` (`0xCF8`) / `CONFIG_DATA` (`0xCFC–0xCFF`), fixed-capacity device slots with 256-byte config headers, BAR size-mask probing, and open-bus all-1s reads for absent slots.
  3. **IDE/ATA PIO controller** (`src/emu/emu_ide.{h,c}`): primary (`0x1F0–0x1F7` + `0x3F6`) and configurable secondary channel, master/slave drives backed by caller-supplied memory buffer or sector callbacks (no host filesystem access), 28/48-bit LBA `READ`/`WRITE`, `IDENTIFY`, `FLUSH CACHE`, `SET FEATURES`, and IRQ14 line hook.
- **Explicitly deferred**:
  - **Local APIC / I/O APIC** (optional in `ADR-0324`): deferred to a separate follow-up card if/when required by a test kernel.
  - **GUI backends & host filesystem passthrough**: prohibited by `ADR-0324` §2.6.
- **Related**: `ADR-0324` (M5), `TC-559` (M5a), `INV-01`, `INV-05`, `INV-07`, `INV-08`.

## Design Plan

1. **Changes per file**:
   - `src/emu/emu_vga.h` / `src/emu/emu_vga.c`: define `EmuVga` holding register banks (misc output, sequencer, CRTC, graphics controller, attribute controller + flip-flop, DAC palette `256 x 3` RGB6, Input Status 1 retrace state), Bochs VBE/BGA registers (`ID=0xB0C5`, `XRES`, `YRES`, `BPP`, `ENABLE`, `BANK`, `VIRT_WIDTH`, `VIRT_HEIGHT`, `X_OFFSET`, `Y_OFFSET`), and a non-owning pointer to caller-supplied VRAM (`uint8_t *vram`, `size_t vram_size`). Expose separate `EmuDevOps` for VGA ports (`0x3C0–0x3DF`), VBE dispi ports (`0x01CE–0x01CF`), legacy VGA MMIO (`0xA0000–0xBFFFF`), and optional LFB MMIO (default `0xE0000000`). Provide `emu_vga_init`, `emu_vga_reset`, `emu_vga_register`, and read-only helpers `emu_vga_text_cell(vga, col, row)` and `emu_vga_fb_info(...)` for headless inspection.
   - `src/emu/emu_pci.h` / `src/emu/emu_pci.c`: define `EmuPciDevice` (BDF tuple, `uint8_t config[256]`, `uint32_t bar_mask[6]`, `uint32_t bar_type[6]`, optional read/write config hooks) and `EmuPciBus` (`EMU_PCI_MAX_DEVICES = 8`, `uint32_t config_addr`). Register port `0xCF8` (32-bit `CONFIG_ADDRESS` with enable bit 31) and `0xCFC–0xCFF` (`CONFIG_DATA`, byte/word/dword little-endian). Implement BAR size-mask probing when guest writes `0xFFFFFFFF` to a BAR slot. Absent BDF slots return all-1s (`0xFF`/`0xFFFF`/`0xFFFFFFFF`). Provide `emu_pci_init`, `emu_pci_reset`, `emu_pci_register`, `emu_pci_add_device`, `emu_pci_set_bar`, `emu_pci_config_read`, and `emu_pci_config_write`.
   - `src/emu/emu_ide.h` / `src/emu/emu_ide.c`: define `EmuIdeSectorOps` (`read_sector`, `write_sector`, `user`), `EmuIdeDrive` (present flag, total sectors, 28/48-bit LBA support, model/serial strings, backing flat buffer or sector callbacks), and `EmuIde` (two drives, task-file registers for LBA28/LBA48, 512-byte sector PIO buffer, transfer state/offset/remaining sectors, `dev_ctrl` incl. `nIEN` and `SRST`, `irq_fn`/`irq_user`, `irq_num`). Register command block (default `0x1F0–0x1F7`) and control block (default `0x3F6`, alternate status read / device control write). Support `IDENTIFY DEVICE` (`0xEC`), `READ SECTORS` (`0x20`/`0x21`), `READ SECTORS EXT` (`0x24`), `WRITE SECTORS` (`0x30`/`0x31`), `WRITE SECTORS EXT` (`0x34`), `FLUSH CACHE` (`0xE7`/`0xEA`), and `SET FEATURES` (`0xEF`). Out-of-range LBAs or unsupported commands set `ERR` + `ABRT`.
   - `src/CMakeLists.txt`: append `emu/emu_vga.c`, `emu/emu_pci.c`, and `emu/emu_ide.c` to the existing `tatum_emu` static library target (no new library targets; preserves one-way dependency on `tatum_asm`).
   - `tests/unit/CMakeLists.txt`: register `test_emu_m5b` linking `tatum_emu` and `tatum_asm`.
   - `tests/unit/test_emu_m5b.c`: TDD unit tests covering:
     1. `emu_vga_text_and_vbe_lfb`: VGA register index/data R/W, attribute flip-flop reset via `0x3DA`, deterministic retrace bit toggling via `tick`, text-mode cell writes at `0xB8000` and helper readback, Bochs VBE `ID=0xB0C5` read, resolution/BPP/enable programming, banked `0xA0000` writes, and LFB MMIO writes into caller VRAM.
     2. `emu_pci_config_and_bar_probe`: `CONFIG_ADDRESS` enable bit gating, absent slot all-1s reads, 1/2/4-byte little-endian `CONFIG_DATA` R/W, header initialization, and BAR size-mask probing (`0xFFFFFFFF` write -> mask readback -> base restore).
     3. `emu_ide_identify_and_pio_rw`: `IDENTIFY` (`0xEC`) signature/sector-count words, LBA28 `WRITE SECTORS` (`0x30`) + `READ SECTORS` (`0x20`) round-trip via 16-bit and 32-bit PIO, LBA48 `WRITE EXT` (`0x34`) + `READ EXT` (`0x24`) round-trip, out-of-range LBA `ABRT`, `SRST` soft reset, `nIEN` IRQ suppression, and both flat-buffer and callback-backed drives.
     4. `emu_m5b_bus_integration`: attach VGA, PCI, and IDE to a single `EmuBus` alongside `ExecCpu` and verify port `IN`/`OUT` instructions drive PCI config discovery and IDE `IDENTIFY` end-to-end.
   - `docs/high-level-design.md` & `docs/zh-Hans/high-level-design.md`: note `emu_vga`, `emu_pci`, and `emu_ide` under `tatum_emu` (bump version `0.101` -> `0.102`).
2. **Approach**:
   - Strictly clean-room C11 per VGA register conventions, Bochs VBE/BGA dispi register spec, PCI Local Bus Spec (Type-1 config mechanism), and ATA/ATAPI PIO spec.
   - Zero heap allocation (`malloc`), zero global mutable state, zero host wall-clock calls, zero host filesystem access (`INV-05`, `INV-08`, `ADR-0324` §2.3 & §2.6).
   - Follows the exact `EmuDevOps` registration pattern established by `TC-559` (`emu_ps2_8042.c` uses separate `EmuDevOps` when port offsets are non-contiguous, keeping unmapped holes open-bus).
   - Multi-byte data port access on IDE `0x1F0` handles 8/16/32-bit little-endian transfers directly inside the device handler; control/status registers are byte-oriented.
   - Deterministic `emu_vga_tick` advances the vertical-retrace phase counter cleanly without touching host clocks.
3. **Compatibility and impact**:
   - Zero changes to `tatum_util`, `tatum_asm`, `tatum_preproc`, `tatum_pipeline`, `tatum_embed`, or any CLI binary (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`, `tatum-objdump`, `tatum-objcopy`).
   - Zero changes to existing M5a devices (`emu_bus`, `emu_pic8259`, `emu_pit8254`, `emu_uart16550`, `emu_rtc146818`, `emu_ps2_8042`) or `test_emu.c`.
   - Adds 3 source/header pairs to `tatum_emu` and 1 new unit test binary `test_emu_m5b`.
4. **Alternatives rejected**:
   - Allocating VRAM inside `EmuVga` via `malloc` (rejected: breaks the zero-allocation, caller-owned-memory invariant established in `TC-559`).
   - Including Local APIC / I/O APIC in this card (rejected: `ADR-0324` explicitly marks APIC optional, and combining VGA+PCI+IDE+APIC makes one review slice too broad; APIC belongs in a focused `TC-561` if needed).
   - Backing IDE drives with `fopen`/`fread`/`fwrite` host files (rejected: violates `ADR-0324` §2.6 "no host filesystem passthrough").
   - Folding `emu_vga`, `emu_pci`, and `emu_ide` tests into `tests/unit/test_emu.c` (rejected: keeping `test_emu_m5b.c` separate keeps each test binary small, fast, and aligned with the M5a/M5b split).
   - Full planar VGA Mode X/13h bit-plane rendering engine (rejected: headless bootloaders and minimal kernels only need text mode, register read/write, and Bochs VBE linear framebuffer; full CRT rasterization is out of scope without a GUI).
5. **Verification**:
   - TDD red first in `tests/unit/test_emu_m5b.c` before implementing device logic.
   - Windows Debug & Release builds (0 warnings, `/W4`).
   - `test_emu_m5b.exe` and `test_emu.exe` passing (Debug & Release).
   - `python tools/format.py` clean on all new C/H files.
   - `python tools/verify.py --gates-only` and `ctest` regression check (Debug/Release).

## DoD

- [x] Owner sets `TC-560` to `Confirmed` before implementation edits.
- [x] TDD red recorded before implementation.
- [x] `tatum_emu` builds cleanly in Debug & Release with 0 warnings.
- [x] `EmuVga`, `EmuPciBus`, and `EmuIde` implemented with zero global state, zero malloc, zero wall-clock calls, and zero host filesystem access.
- [x] `test_emu_m5b` passes all 4 test suites (Debug & Release) and `test_emu` remains green.
- [x] `docs/high-level-design.md` (`v0.102`) and `docs/zh-Hans/high-level-design.md` updated; handoff written and `.ai` indexes regenerated.

## Deviations

- `test_m5b_bus_integration` runs in 32-bit mode (`exec_init(&cpu, 32, ...)`) instead of 16-bit with `0x66` prefix because existing `src/exec.c:1327` computes `IN`/`OUT` DX width as `(md.bits == 16 || md.op66 ? 2 : 4)`, which mis-decodes `0x66 ED`/`0x66 EF` in 16-bit mode as 16-bit instead of 32-bit. `src/exec.c` is outside `TC-560`'s whitelist and was left untouched; noted in `SESSION-20270103-02.md` for a separate fix.
- `src/emu/emu_vga.c` sets `VIRT_WIDTH = XRES` and `VIRT_HEIGHT = YRES` on mode writes (rather than only raising them) so shrinking from the reset default `640x480` to `320x200` updates stride to `320 * 4`.
