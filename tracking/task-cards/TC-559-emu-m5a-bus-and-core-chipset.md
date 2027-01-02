---
card_id: TC-559
title: "System-mode M5a: isolated src/emu/ deterministic device bus and core PC chipset (PIC, PIT, UART, CMOS/RTC, 8042 PS/2 + A20)"
status: Done
level: L1
adr: [ADR-0324]
created: 2027-01-03
owner: funnyddq
whitelist:
  - src/CMakeLists.txt
  - src/emu/emu_bus.h
  - src/emu/emu_bus.c
  - src/emu/emu_pic8259.h
  - src/emu/emu_pic8259.c
  - src/emu/emu_pit8254.h
  - src/emu/emu_pit8254.c
  - src/emu/emu_uart16550.h
  - src/emu/emu_uart16550.c
  - src/emu/emu_rtc146818.h
  - src/emu/emu_rtc146818.c
  - src/emu/emu_ps2_8042.h
  - src/emu/emu_ps2_8042.c
  - tests/unit/CMakeLists.txt
  - tests/unit/test_emu.c
  - docs/high-level-design.md
  - docs/zh-Hans/high-level-design.md
  - tracking/task-cards/TC-559-emu-m5a-bus-and-core-chipset.md
---

# TC-559 — System-Mode M5a: Isolated `src/emu/` Bus and Core PC Chipset

- **Goal**: Implement the first slice of `ADR-0324` M5 — create the isolated, zero-global-state, pure-C11 `tatum_emu` static library under `src/emu/` providing the deterministic device bus (`EmuBus`, `EmuDevOps`, port-I/O and MMIO dispatch, deterministic `tick` / `reset`, and `ExecCpu` port hook attachment) plus the five core PC chipset devices:
  1. Dual **8259A PIC** (`0x20/0x21` master, `0xA0/0xA1` slave, cascade IRQ2, ICW1–ICW4, OCW1–OCW3, EOI/specific-EOI, IMR/IRR/ISR, interrupt vector acknowledge).
  2. **8254 PIT** (`0x40–0x43`, channels 0–2, modes 0/2/3, LSB/MSB/latch access, deterministic tick countdown raising IRQ0).
  3. **16550 UART** (`COM1` `0x3F8–0x3FF`, DLAB/divisor latch, THR/RBR/IER/IIR/FCR/LCR/MCR/LSR/MSR, deterministic TX/RX ring buffers with optional host byte callbacks, IRQ4).
  4. **MC146818 CMOS/RTC** (`0x70/0x71`, 128-byte NVRAM, NMI disable bit 7 on index port, deterministic time registers driven by explicit ticks or caller-supplied initial time — never host wall clock).
  5. **8042 PS/2 controller + A20 gate** (`0x60/0x64` data/status/command, output port bit 1 wired to `cpu->a20_enabled`, fast A20 port `0x92` option, scancode input queue raising IRQ1).
  - **Deferred to M5b** (separate follow-up card `TC-560`): VGA/Bochs VBE headless framebuffer, PCI config space (`0xCF8/0xCFC`), and IDE/ATA PIO over caller-supplied memory/callbacks (plus optional local APIC if needed).
- **Related**: `ADR-0324` (M5), `TC-558` (M4), INV-01, INV-05, INV-07, INV-08.

## Design Plan

1. **Changes per file**:
   - `src/emu/emu_bus.h` / `src/emu/emu_bus.c`: define `EmuDevOps` (`read`, `write`, `tick`, `reset`), `EmuPortRange`, `EmuMmioRange`, and `EmuBus` (fixed-capacity arrays, zero heap allocation, zero global mutable state). Provide `emu_bus_init`, `emu_bus_register_port`, `emu_bus_register_mmio`, `emu_bus_port_in`, `emu_bus_port_out`, `emu_bus_mmio_read`, `emu_bus_mmio_write`, `emu_bus_tick(bus, cycles)`, `emu_bus_reset`, and `emu_bus_attach(ExecCpu *cpu, EmuBus *bus)` (installs `on_port_in`/`on_port_out` with `bus` as `user` without changing `ExecCpu` ABI or linking devices into `tatum_asm`). Unmapped port reads return `0xFF`/`0xFFFF`/`0xFFFFFFFF` masked to `width` (PC open-bus convention); unmapped writes are ignored.
   - `src/emu/emu_pic8259.h` / `src/emu/emu_pic8259.c`: dual 8259A controller (`EmuPic8259`). Supports ICW1–ICW4 initialization sequence, OCW1 (`IMR`), OCW2 (non-specific & specific EOI), OCW3 (read `IRR`/`ISR`), master/slave cascade on IRQ2, `emu_pic8259_raise_irq(pic, irq)`, `emu_pic8259_lower_irq(pic, irq)`, `emu_pic8259_has_pending(pic)`, and `emu_pic8259_ack(pic)` returning the winning vector (or `-1` if none). Registers ports `0x20–0x21` and `0xA0–0xA1`.
   - `src/emu/emu_pit8254.h` / `src/emu/emu_pit8254.c`: 8254 programmable interval timer (`EmuPit8254`). Channels 0–2 with reload value, current counter, access mode (lo/hi/lo-hi), latch command, operating modes 0 (interrupt on terminal count), 2 (rate generator), and 3 (square wave), status/output bit. Advances strictly via `tick(cycles)` using caller-configured clock divider (no wall clock). Fires optional `irq0_cb(user, asserted)` or raises IRQ0 on the attached `EmuPic8259`. Registers ports `0x40–0x43`.
   - `src/emu/emu_uart16550.h` / `src/emu/emu_uart16550.c`: headless 16550 UART (`EmuUart16550`, configurable base port, default `0x3F8`). Implements RBR/THR, IER, IIR, FCR (FIFO enable/clear), LCR (incl. DLAB), MCR (incl. loopback mode), LSR (`DR`/`THRE`/`TEMT`), MSR, SCR, and DLL/DLM. Includes fixed-size TX/RX ring buffers (zero malloc), `emu_uart16550_push_rx(uart, byte)`, `emu_uart16550_pop_tx(uart, &out)`, and optional TX byte callback / IRQ4 line hook.
   - `src/emu/emu_rtc146818.h` / `src/emu/emu_rtc146818.c`: MC146818 CMOS/RTC (`EmuRtc146818`). Ports `0x70` (index + bit 7 NMI mask) and `0x71` (data). 128-byte CMOS array with caller-settable initial BCD/binary time registers (`0x00–0x09`), status registers A/B/C/D, deterministic 1 Hz tick accumulator driven exclusively by `tick(cycles)` (never `time()` / host clock), and periodic/alarm IRQ8 hook (optional).
   - `src/emu/emu_ps2_8042.h` / `src/emu/emu_ps2_8042.c`: 8042 PS/2 keyboard controller + A20 (`EmuPs28042`). Ports `0x60` (data) and `0x64` (status/command), plus optional fast A20 port `0x92`. Implements controller commands `0x20`/`0x60` (read/write config byte), `0xAA` (self-test -> `0x55`), `0xAB` (interface test -> `0x00`), `0xAD`/`0xAE` (disable/enable keyboard), `0xD0`/`0xD1` (read/write output port, bit 1 drives optional `a20_cb(user, enabled)` or `cpu->a20_enabled`), `0xFE` (reset request flag). Fixed-size scancode RX queue with `emu_ps2_8042_push_key(ps2, scancode)` raising IRQ1.
   - `src/CMakeLists.txt`: add static library target `tatum_emu` containing the six `src/emu/*.c` files, linking `tatum_asm` (for `ExecCpu` declaration only — `tatum_asm` does **not** depend on `tatum_emu`, strictly preserving one-way isolation per `ADR-0324` §2.3).
   - `tests/unit/CMakeLists.txt`: register `test_emu` linking `tatum_emu` and `tatum_asm`.
   - `tests/unit/test_emu.c`: TDD unit tests covering:
     1. `emu_bus_port_and_mmio_dispatch`: registration, width masking (1/2/4 bytes), open-bus reads, overlapping rejection/first-match order, `reset`/`tick` fan-out, and `emu_bus_attach` with a real `ExecCpu` executing `IN`/`OUT` instructions.
     2. `emu_pic8259_icw_cascade_and_eoi`: dual 8259A ICW1–ICW4 init (master `0x20`, slave `0x28`), masking via IMR, priority resolution, slave IRQ12 cascading through master IRQ2, vector acknowledge, and non-specific/specific EOI.
     3. `emu_pit8254_modes_and_latch`: mode 0 terminal count, mode 2 periodic IRQ0 ticks, mode 3 square wave, lo/hi byte access, and counter latch stability.
     4. `emu_uart16550_tx_rx_dlab_and_loopback`: DLAB divisor programming, TX output buffer/callback, RX injection + `LSR.DR` + IIR priority + IRQ4 assert/clear, and MCR loopback mode.
     5. `emu_rtc146818_cmos_nmi_and_det_tick`: NMI disable bit, CMOS NVRAM R/W, BCD time rollover after deterministic ticks (no host clock), and `reset` determinism.
     6. `emu_ps2_8042_a20_and_scancode`: self-test `0xAA` -> `0x55`, output port `0xD0`/`0xD1` toggling A20 callback and `cpu->a20_enabled`, fast A20 port `0x92`, and scancode queue raising IRQ1.
   - `docs/high-level-design.md` & `docs/zh-Hans/high-level-design.md`: document `tatum_emu` (`src/emu/`) as a separate static library target with strictly one-way dependency on `tatum_asm` (bump version `0.100` -> `0.101`).
2. **Approach**:
   - Strictly clean-room C11 per Intel 8259A, 8254, NS16550A, MC146818, and IBM PC/AT 8042 datasheets; zero code copied from QEMU, Bochs, or PCjs (read-only architectural reference only).
   - Fixed-size structs owned by the caller — **zero `malloc`**, **zero global mutable state**, **zero host wall-clock calls** (`INV-05`, `INV-08`).
   - One-way layering: `tatum_emu` -> `tatum_asm` (only for `ExecCpu` hook attachment); `tatum_core`/`tatum_asm`/`tatum_embed`/`tatum` are completely untouched and gain zero device-model bloat.
   - Multi-byte port I/O on 8-bit legacy devices splits cleanly in `emu_bus.c` or inside each device's `read`/`write` handler (little-endian byte order, matching x86 port semantics).
3. **Compatibility and impact**:
   - Zero changes to `src/exec*`, `include/tatum*`, `tatum_asm`, `tatum_pipeline`, `tatum_embed`, or any CLI binary (`tatum`, `tatum-dbg`, `tatum-link`, etc.).
   - Zero impact on any existing unit test, golden test, or `bochs_diff.py`.
   - New optional static library `tatum_emu` and unit test `test_emu`.
4. **Alternatives rejected**:
   - Implementing all 8 M5 devices (including VGA/VBE, PCI, IDE/ATA) in a single task card (rejected: too large to review/verify cleanly in one slice; splitting into M5a core chipset and M5b graphics/storage/PCI mirrors M2a/M2b).
   - Putting `emu_*` inside `tatum_asm` (rejected: directly violates `ADR-0324` §2.3 architectural isolation).
   - Using `time()` / `clock()` for MC146818 RTC or 8254 PIT (rejected: violates `INV-08` determinism).
   - Heap-allocating device lists in `EmuBus` (rejected: unnecessary complexity and allocator dependency; fixed-capacity arrays keep `tatum_emu` deterministic and zero-alloc).
5. **Verification**:
   - TDD red first in `tests/unit/test_emu.c` before implementing device logic.
   - Windows Debug & Release builds (0 warnings, `/W4`).
   - `test_emu.exe` passing (Debug & Release).
   - Full `python tools/verify.py --gates-only` and `ctest` regression check (Debug/Release).
   - `python tools/format.py` clean on all new C/H files.

## DoD

- [x] Owner sets `TC-559` to `Confirmed` before implementation edits.
- [x] TDD red recorded before implementation.
- [x] `tatum_emu` static library builds cleanly in Debug & Release with 0 warnings.
- [x] `EmuBus`, `EmuPic8259`, `EmuPit8254`, `EmuUart16550`, `EmuRtc146818`, and `EmuPs28042` implemented with zero global state, zero malloc, and zero wall-clock calls.
- [x] `test_emu` passes all 6 test suites (Debug & Release).
- [x] `docs/high-level-design.md` (`v0.101`) and `docs/zh-Hans/high-level-design.md` updated; handoff written and `.ai` indexes regenerated.

## Deviations

None yet.
