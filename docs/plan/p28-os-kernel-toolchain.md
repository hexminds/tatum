---
title: "Phase P28 Development Plan: OS Kernel & User-Mode Shell Toolchain Enablement"
doc_id: PLAN-P28
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: plan
source_of_truth: true
---

# Phase P28 Development Plan: OS Kernel & User-Mode Shell Toolchain Enablement

> **Audience**: any human or AI contributor picking up Phase P28 batches in `tatum`.
> **Authoritative rules**: follow [`AGENTS.md`](../../AGENTS.md) at all times (English for all new
> code/comments/ADRs/task cards/handoffs/commits; `Proposed → Accepted` ADR before L2 code;
> `Confirmed` task card before Yellow-zone code; TDD red-before-green; full Debug/Release `ctest`
> and pre-commit gates).

---

## 1. Goal and Downstream Alignment (`matum` T-19 – T-22)

`tatum` already provides ~90% of the assembler and linker primitives needed for x86-64 bare-metal OS
development (`bits 16/32/64`, privileged instructions such as `lgdt`/`lidt`/`ltr`/`invlpg`/
`rdmsr`/`wrmsr`/`mov cr*`/`swapgs`/`syscall`/`iretq`/`cli`/`sti`/`hlt`/`fxsave`/`xsave`, `lock`
atomics and `mfence`/`lfence`/`sfence`, and static ELF64 high-half `--image-base` + `--lma-base` +
`R_X86_64_32S` relocations from `TC-382` / ADR-0240). `matum` T-18 already boots a minimal x64
kernel and prototype Shell in Bochs.

Phase P28 closes the **remaining five concrete toolchain gaps** that block building a practical,
multi-tasking x86-64 OS kernel and standalone Ring-3 command-line Shell (`matum` T-20 → T-22):

| `matum` OS Milestone | Required `tatum` Capability | P28 Batch |
| --- | --- | --- |
| **T-21** (Ring-3 user mode, `syscall`/`sysret` return, 64-bit FPU context switch) | 64-bit `sysretq` (`48 0F 07`) and 64-bit FPU/XSAVE form audit (`fxsave64`/`fxrstor64`/`xsave64`/`xrstor64`) | **P28-M1** |
| **T-20** (`.bss` zeroing at boot, E820 PMM avoiding kernel image, 4-level VMM per-section RX/RO/RW+NX mapping) | Linker-synthesized boundary symbols (`__image_start`, `__text_start`/`__text_end`, `__rodata_start`/`__rodata_end`, `__data_start`/`__data_end`, `__bss_start`/`__bss_end`, `_end`) with `PROVIDE`-like override semantics | **P28-M2** |
| **T-20** (Multi-file bare-metal kernel image for simple 16→32→64 bootloader, `.multiboot`/`.boot` header placement, custom kernel tables) | `tatum-link` flat binary output (`--oformat=binary`) and light section ordering/placement (fulfills P26-M2 / ADR-0240 §5) | **P28-M3** |
| **T-20 / T-21 / T-22** (QEMU + GDB source-level debugging of `#PF`, context switches, and Ring-3 transitions) | `tatum-link` ELF64 `.symtab`/`.strtab` emission and DWARF `.debug_*` section preservation & relocation | **P28-M4** |
| **T-22** (Standalone Ring-3 ELF64 Shell & user programs sharing `libuser.a`) | ELF64 `.a` static archives in `tatum-ar` and on-demand member pulling in `tatum-link` | **P28-M5** |

### Non-Goals
- No full GNU `ld` linker-script language or Turing-complete expression engine inside `tatum-link`.
- No C standard library or OS runtime inside `tatum` (belongs to `matum` / OS repo).
- No dynamic ELF64 loader or PIC runtime inside the OS kernel; P28-M5 targets static `.a` archives.
- No changes to existing default outputs when new options/symbols are unused (byte-for-byte
  backwards compatibility).

---

## 2. Batch Execution Order and Dependencies

```mermaid
flowchart LR
    M1["P28-M1: sysretq & 64-bit context insns (L1, TC only)"] --> M2["P28-M2: Linker boundary symbols (L2, ADR)"]
    M2 --> M3["P28-M3: --oformat=binary & light section order (L2, ADR)"]
    M2 --> M4["P28-M4: ELF64 .symtab & DWARF passthrough (L2, ADR)"]
    M4 --> M5["P28-M5: ELF64 .a archives in tatum-ar & tatum-link (L2, ADR)"]
```

| Batch | Level | ADR Required | Suggested Order | Primary Modules |
| --- | :---: | :---: | :---: | --- |
| **P28-M1** | L1 | No (Layer-1 `insns.dat` rows) | 1 | `tools/insns.dat`, `src/lang_insn_tables.{c,h}`, `tests/unit/test_lang_asm.c`, `tests/unit/test_lang_disasm.c` |
| **P28-M2** | L2 | Yes | 2 | `src/link/link_internal.h`, `src/link/link_merge.c`, `src/link/link_elf_out.c`, `src/link/link_pe.c` |
| **P28-M3** | L2 | Yes | 3 | `src/link/link_main.c`, `src/link/link_internal.h`, `src/link/link_elf_out.c`, `src/link/link_bin.c` (new) |
| **P28-M4** | L2 | Yes | 4 | `src/link/link_elf.c`, `src/link/link_elf_out.c`, `src/link/link_internal.h` |
| **P28-M5** | L2 | Yes | 5 | `src/ar/ar_elf.c` (new), `src/ar/ar_lib.c`, `src/ar/ar_main.c`, `src/link/link_lib.c`, `src/link/link_main.c` |

---

## 3. Detailed Batch Specifications (AI Handoff Ready)

### P28-M1: 64-Bit OS Privileged Instruction Audit & Gap Fill (L1)

- **Problem**: `tools/insns.dat:2624` defines only `sysret` (`FIXED.0F07`, 32-bit compatibility
  mode return). Returning from Ring-0 to 64-bit Ring-3 (`matum` T-21) requires `REX.W` (`48 0F 07`),
  spelled `sysretq` (exact mirror of `iretq` at `tools/insns.dat:2786`, `FIXED.m64.48CF`).
- **Scope**:
  1. Add `sysretq void FIXED.m64.480F07 x86-64` to `tools/insns.dat` (reject outside 64-bit mode,
     keep bare `sysret` as `0F 07`).
  2. Audit `fxsave64`, `fxrstor64`, `xsave64`, `xrstor64` (and `xsaveopt`/`xsaveopt64` if needed
     for 64-bit FPU/SIMD context switch): add any missing Layer-1 rows (`REX.W` `48 0F AE /0`, `/1`,
     `/4`, `/5` with `B64` / `x86-64` gating).
  3. Regenerate `src/lang_insn_tables.{c,h}` via `python tools/gen_insn_tables.py`.
- **Verification**:
  - TDD red-before-green in `tests/unit/test_lang_asm.c` (bytes `48 0F 07` in `bits 64`, rejected in
    `bits 16`/`bits 32`) and `tests/unit/test_lang_disasm.c` round-trip.
  - `python tests/check_insn_tables.py`, `tests/compare_nasm/nasm_diff.py`, `iced_check.py`.
  - Full Debug/Release `ctest -E "^web_demo_smoke$"`.

---

### P28-M2: `tatum-link` Linker-Synthesized Boundary Symbols (L2 / ADR Required)

- **Problem**: `tatum-link` defines no section/image boundary symbols, forcing OS kernels to
  hardcode image size or rely on external post-processing scripts for `.bss` zeroing, PMM free-page
  discovery, and VMM page-table permission setup.
- **Target Contract (to be pinned in ADR)**:
  - Canonical linker-provided symbol set (static ELF64/ELF32 and PE32+/PE32):
    - `__image_start` (VMA of image base)
    - `__text_start`, `__text_end` (start/end VMA of `.text` / RX code)
    - `__rodata_start`, `__rodata_end` (start/end VMA of `.rodata`)
    - `__data_start`, `__data_end` (start/end VMA of `.data`)
    - `__bss_start`, `__bss_end` (start/end VMA of `.bss`)
    - `_end`, `__kernel_end` (end VMA of the whole image including `.bss`)
  - **`PROVIDE` semantics**: a boundary symbol is synthesized **only if referenced** by an input
    object and **not already defined** by user code (a user-defined symbol of the same name wins
    without a duplicate-symbol error).
  - **Resolution order**: `link_merge_symbols()` marks unresolved references to known boundary
    names as `LINK_SYM_SYNTH` (instead of reporting `LK002` undefined symbol); after section layout
    computes final VMAs (`link_elf_layout` / `link_pe_layout`), the writer fills each `LINK_SYM_SYNTH`
    value before applying relocations (`R_X86_64_64`, `R_X86_64_PC32`, `R_X86_64_32S`, COFF
    `REL32`/`ADDR64`).
  - When a section is absent (e.g. no `.bss`), its `*_start == *_end` equals the end of the
    preceding section (valid zero-length range so `rep stosb` / `while (p < __bss_end)` is a safe
    no-op).
- **Verification**:
  - Unit tests in `test_link_elf.c` and `test_link_pe.c`: referencing `__bss_start`/`__bss_end`/`_end`
    via RIP-relative `lea` and 64-bit `dq`; empty `.bss` (`start == end`); user override wins;
    output without boundary refs is byte-identical.
  - E2E checks in `tests/link/elf64_e2e.py` and `tests/link/pe64_e2e.py`; full Debug/Release `ctest`.

---

### P28-M3: `tatum-link` Flat Binary Output (`--oformat=binary`) & Light Section Ordering (L2 / ADR Required)

- **Problem**:
  1. Custom 16→32→64 bootloaders (like `matum/tests/x64_os/boot/loader.asm`) often want a flat raw
     kernel binary linked from multiple `.o`/`.obj` files at a fixed `--image-base`.
  2. `link_elf_out.c` folds all sections into fixed `.text`/`.rodata`/`.data`/`.bss`, preventing
     kernels from placing `.multiboot` / `.boot` at offset 0 or preserving custom table sections
     (`.init_array`, `.drivers`).
- **Target Contract (to be pinned in ADR; closes P26-M2 / ADR-0240 §5)**:
  1. **`--oformat=binary` (or `-f bin` on `tatum-link`)**:
     - Accepts static ELF64/ELF32 or COFF64/COFF32 object inputs (rejects `-l` dynamic imports with
       `LK009`).
     - Lays out sections sequentially starting at `--image-base` (default `0`), resolves all
       relocations and M2 boundary symbols, writes raw `.text`/`.rodata`/`.data` bytes padded by
       section alignment, and omits `.bss` trailing zeros from the file (while `__bss_start` /
       `__bss_end` / `_end` still reflect their in-memory VMAs).
  2. **Light section ordering / retention (no full linker script parser)**:
     - Add repeatable CLI option `--section-first <name>` (e.g. `--section-first .multiboot` or
       `--section-first .boot`) to place named input sections at the very beginning of the RX
       segment before `.text` (preserving exact input order and alignment).
     - Optionally allow `--keep-section <name>` to retain a named read-only/writable section
       unfolded with auto-synthesized `__start_<name>` / `__stop_<name>` boundary symbols (GNU ld
       convention for `.init_array` / driver tables).
- **Verification**:
  - Multi-`.o` link to `--oformat=binary` at both low physical base (`0x100000`) and high-half VMA
    (`0xFFFFFFFF80100000`), verifying exact patched bytes and omitted `.bss`.
  - `--section-first .multiboot` verifying Multiboot2 magic `0xE85250D6` lands at file offset `0`.
  - Full Debug/Release `ctest`.

---

### P28-M4: `tatum-link` ELF64 `.symtab` & DWARF Debug Preservation (L2 / ADR Required)

- **Problem**: `tatum -g -f elf64` produces DWARF 3 `.debug_info`/`.debug_abbrev`/`.debug_line`/
  `.debug_aranges`, but `tatum-link` drops `.debug_*` sections and emits no `.symtab` in linked
  `ET_EXEC`, blocking `QEMU + GDB` source-level kernel debugging.
- **Target Contract (to be pinned in ADR)**:
  1. **`.symtab` + `.strtab` emission in ELF64 `ET_EXEC`** (opt-in via `-g` / `--emit-symtab` or
     default for static ELF64 — decide in ADR to keep existing binary-exact tests unaffected if
     needed): emit defined global/local symbols with final linked `st_value` and `st_shndx`, so
     `gdb -ex "symbol-file kernel.elf"` immediately resolves function names, addresses, and
     backtraces.
  2. **DWARF `.debug_*` passthrough & relocation**: when input `.o` files carry `.debug_info`,
     `.debug_abbrev`, `.debug_line`, `.debug_aranges` (and their `.rela.debug_*`), preserve and
     concatenate them into the output `ET_EXEC` (non-`SHF_ALLOC`, outside `PT_LOAD`) and apply
     their `.rela.debug_*` relocations against final section VMAs.
- **Verification**:
  - Link multi-file `tatum -g -f elf64` objects with `tatum-link`, inspect output ELF64 section
    headers, `.symtab` entries, and relocated `.debug_line` / `.debug_info` addresses in
    `test_link_elf.c` and `tests/link/elf64_e2e.py` (and `llvm-symbolizer` / `objdump` if present).
  - Verify existing non-`-g` ELF64 tests remain unchanged.

---

### P28-M5: ELF64 `.a` Static Archives in `tatum-ar` and `tatum-link` (L2 / ADR Required)

- **Problem**: `tatum-ar` and `tatum-link` currently handle OMF and COFF `.lib` archives only.
  `matum` T-22 Ring-3 user-mode Shell and standalone ELF64 user programs need reusable static
  libraries (`libuser.a`).
- **Target Contract (to be pinned in ADR)**:
  1. **`tatum-ar`**: add `src/ar/ar_elf.c` to validate ELF64 `ET_REL` members and collect defined
     `STB_GLOBAL`/`STB_WEAK` symbols (reject mixing ELF with COFF/OMF via `AR008`). Write standard
     GNU/SVR4 `!<arch>\n` archives with `/` (big-endian 32-bit symbol index) and `//` longnames
     (supporting `r`/`d`/`t`/`x`).
  2. **`tatum-link`**: extend `src/link/link_lib.c` + `src/link/link_main.c` so ELF64 static mode
     searches `-L` for `lib<name>.a` on `-l <name>` and pulls only members defining currently
     unresolved symbols (iterating to fixed point, matching `link_lib_resolve_coff()`).
- **Verification**:
  - Unit tests in `test_ar_lib.c` (ELF64 archive create/list/extract/delete + `AR008` mix reject).
  - E2E tests in `tests/link/ar_e2e.py` and `tests/link/elf64_e2e.py`: pack multi-object
    `libuser.a`, link a static ELF64 program with `-L ... -l user`, verify on-demand pulling
    (unreferenced members excluded) and exact output bytes; full Debug/Release `ctest`.

---

## 4. Cross-AI Handoff and Execution Protocol

Any AI session picking up the next uncompleted P28 batch must follow these exact steps:

1. **Boot sequence** (`AGENTS.md` §2):
   - Run `python tools/check_context_budget.py --boot`.
   - Read `docs/development-status.md` + latest `.ai/sessions/SESSION-*.md` + this plan.
2. **Pre-code authorization**:
   - **P28-M1 (L1)**: create English task card `.ai/task-cards/TC-390-p28-m1-*.md` (`status: Draft` → confirm → `Confirmed`).
   - **P28-M2..M5 (L2)**: create English ADR `docs/adr/0245-*.md` (`status: Proposed` → confirm → `Accepted`) and matching task card (`Confirmed`) before writing C code.
3. **TDD & verification matrix** (`AGENTS.md` §2.2):
   - Write failing tests first (record red phase).
   - Implement within the task card whitelist; format with `python tools/format.py`.
   - Run `python tests/check_insn_tables.py` (for M1), `python tests/gen_diag_codes.py --check`,
     `python tests/gen_test_docs.py --check`, and full **Debug & Release**
     `ctest --test-dir build -C <Config> -E "^web_demo_smoke$" --output-on-failure`.
4. **Doc sync & commit**:
   - Update `docs/plan/roadmap.md`, `docs/development-status.md`, `docs/development-log.md`,
     `docs/design-linker.md` (for M2–M5), and `docs/adr/README.md` (for L2).
   - Bump modified controlled doc versions once (`python tests/doc_version.py --bump ...`), run
     `python tools/gen_ai_index.py`, write `.ai/sessions/SESSION-*.md`, and verify all pre-commit
     gates before committing.
5. **Cross-repo coordination with `matum`**:
   - Never edit files inside `matum/` directly (`AGENTS.md` §6). Once a P28 batch lands, write a
     concise completion receipt to `matum/.ai/inbox/` if `matum` has an open request for it.
